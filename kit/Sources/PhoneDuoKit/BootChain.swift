import Foundation

/// The USB device port of a virtual iPhone, from the host's side. Calls block; a negative number is a failure.
public protocol RestorePort: AnyObject {
    /// Waits until the machine is on the bus.
    func waitOnline() -> Bool
    func reset()
    func write(type: UInt8, request: UInt8, value: UInt16, index: UInt16, _ data: Data) -> Int
    func read(type: UInt8, request: UInt8, value: UInt16, index: UInt16, _ length: Int) -> Data?
    func bulk(endpoint: UInt8, _ data: Data) -> Int
}

/// The files of a firmware that a virtual iPhone's restore system needs, about 230 MB.
public struct BootFiles {
    public let identity: BuildManifest.Identity
    public let version, build: String
    /// Manifest name -> path in the IPSW.
    public let paths: [String: String]

    /// What iBEC is given, in order: the component, its name in the restore's ticket, and iBoot's command for it.
    static let payloads: [(component: String, type: String, command: String)] = [
        ("Ap,RestoreSecurePageTableMonitor", "rspt", "firmware"),
        ("Ap,RestoreTrustedExecutionMonitor", "rtrx", "firmware"),
        ("RestoreTrustCache", "rtsc", "firmware"),
        ("RestoreRamDisk", "rdsk", "ramdisk"),
        ("RestoreDeviceTree", "rdtr", "devicetree"),
        ("RestoreSEP", "rsep", "rsepfirmware"),
        ("RestoreKernelCache", "rkrn", "bootx"),
    ]

    public init(_ manifest: BuildManifest) throws {
        guard let id = manifest.eraseIdentity(board: VirtualBoard.vresearch101, chip: VirtualBoard.chipID) else {
            throw KitError("This firmware isn't made for the virtual iPhone (vresearch101).")
        }
        identity = id
        version = manifest.version
        build = manifest.build
        var p: [String: String] = [:]
        for name in ["iBSS", "iBEC"] + Self.payloads.map(\.component) {
            guard let path = id.path(name) else { throw KitError("The firmware's manifest names no \(name).") }
            p[name] = path
        }
        paths = p
    }

    /// Where a component is kept in a firmware's folder.
    public static func file(_ component: String, in folder: URL) -> URL {
        folder.appendingPathComponent(component.replacingOccurrences(of: ",", with: "-") + ".im4p")
    }

    public func isComplete(in folder: URL) -> Bool {
        let fm = FileManager.default
        return fm.fileExists(atPath: folder.appendingPathComponent("BuildManifest.plist").path)
            && paths.keys.allSatisfy { fm.fileExists(atPath: Self.file($0, in: folder).path) }
    }

    /// Fetches what isn't in the folder yet. A file appears under its name only once it is whole and its checksum right.
    public func fetch(from zip: ZipArchive, to folder: URL, progress: @escaping @Sendable (_ done: UInt64, _ total: UInt64) -> Void) async throws {
        let fm = FileManager.default
        try fm.createDirectory(at: folder, withIntermediateDirectories: true)
        let total = paths.values.reduce(UInt64(0)) { $0 + (zip.entries[$1]?.size ?? 0) }
        var done: UInt64 = 0
        for (component, path) in paths.sorted(by: { $0.key < $1.key }) {
            guard let entry = zip.entries[path] else { throw KitError("The firmware has no \(path).") }
            let file = Self.file(component, in: folder), part = file.appendingPathExtension("part")
            if !fm.fileExists(atPath: file.path) {
                try? fm.removeItem(at: part)
                guard fm.createFile(atPath: part.path, contents: nil) else { throw KitError("Cannot write to \(folder.lastPathComponent).") }
                let h = try FileHandle(forWritingTo: part)
                do {
                    let before = done
                    var here: UInt64 = 0
                    try await zip.extract(path) { chunk, _ in
                        try h.write(contentsOf: chunk)
                        here += UInt64(chunk.count)
                        progress(before + here, total)
                    }
                    try h.close()
                } catch {
                    try? h.close()
                    try? fm.removeItem(at: part)
                    throw error
                }
                try fm.moveItem(at: part, to: file)
            }
            done += entry.size
            progress(done, total)
        }
        let manifest = folder.appendingPathComponent("BuildManifest.plist")
        if !fm.fileExists(atPath: manifest.path) { try await zip.data("BuildManifest.plist", limit: 64 << 20).write(to: manifest, options: .atomic) }
    }

    /// iBSS as the machine runs it. The virtual iPhone's boot ROM is not needed: the engine starts here.
    public static func firstStage(in folder: URL) throws -> Data {
        try Image4.contents(try Image4.payload(try Data(contentsOf: file("iBSS", in: folder))))
    }
    public static let firstStageAddress: UInt64 = 0x7006_c000
    public static let firstStageStack: UInt64 = 0x7800_0000
}

/// Takes a virtual iPhone that has just started iBSS through iBEC to its kernel, the way a restore does: with files
/// exactly as Apple ships them and a ticket Apple's server signs for this one machine.
public final class BootChain {
    public enum Stage: Equatable, Sendable {
        case waiting, signing, sendingFirstLoader, sending(String), startingKernel, handedOver
    }

    let port: RestorePort, files: BootFiles, folder: URL, ecid: UInt64
    let report: (Stage) -> Void
    public typealias Signer = (_ identity: BuildManifest.Identity, _ ecid: UInt64, _ nonce: Data, _ sepNonce: Data) async throws -> Data
    let sign: Signer

    public init(port: RestorePort, files: BootFiles, folder: URL, ecid: UInt64, sign: @escaping Signer = Ticket.fetch, report: @escaping (Stage) -> Void) {
        (self.port, self.files, self.folder, self.ecid, self.sign, self.report) = (port, files, folder, ecid, sign, report)
    }

    /// The nonces iBoot puts in its first string: "... NONC:0123... SNON:4567...".
    static func nonces(_ s: String) -> (Data, Data)? {
        func field(_ name: String) -> Data? {
            guard let r = s.range(of: name + ":") else { return nil }
            let hex = Array(s[r.upperBound...].prefix { $0.isHexDigit }.utf8)
            guard !hex.isEmpty, hex.count % 2 == 0 else { return nil }
            return Data(stride(from: 0, to: hex.count, by: 2).compactMap { UInt8(String(decoding: hex[$0...$0 + 1], as: UTF8.self), radix: 16) })
        }
        guard let ap = field("NONC"), let sep = field("SNON") else { return nil }
        return (ap, sep)
    }

    private func string(_ index: UInt16) -> String? {
        guard let d = port.read(type: 0x80, request: 6, value: 0x300 | index, index: 0x409, 255), d.count > 2 else { return nil }
        return String(data: d.dropFirst(2), encoding: .utf16LittleEndian)
    }

    /// Finds iBoot on the bus and gets a ticket for the nonces it has now. Each stage makes new ones.
    private func ticket(_ stage: String) async throws -> Data {
        for attempt in 0..<20 {
            if attempt > 0 { try await Task.sleep(nanoseconds: 400_000_000) }
            try Task.checkCancellation()
            guard port.waitOnline() else { continue }
            port.reset()
            guard let text = string(1), let (ap, sep) = Self.nonces(text) else { continue }
            _ = port.write(type: 0, request: 9, value: 1, index: 0, Data()) // SET_CONFIGURATION
            report(.signing)
            return try await sign(files.identity, ecid, ap, sep)
        }
        throw KitError("\(stage) didn't answer on the virtual USB port.")
    }

    private func upload(_ component: String, as type: String?, ticket: Data) throws {
        let image = try Image4.personalized(try Data(contentsOf: BootFiles.file(component, in: folder), options: .mappedIfSafe), ticket: ticket, as: type)
        guard port.write(type: 0x41, request: 0, value: 0, index: 0, Data()) >= 0 else { throw KitError("iBoot didn't take \(component).") }
        var at = 0
        while at < image.count {
            let n = min(0x4000, image.count - at)
            guard port.bulk(endpoint: 4, image.part(at, n)!) == n else { throw KitError("Sending \(component) stopped after \(at) of \(image.count) bytes.") }
            at += n
        }
    }

    private func command(_ text: String, request: UInt8 = 0) -> Int {
        port.write(type: 0x40, request: request, value: 0, index: 0, Data(text.utf8) + [0])
    }

    /// bootArguments: what the kernel is told. iBoot takes these from a restore host, and may leave some out.
    public func run(bootArguments: String = "rd=md0 serial=3 -v") async throws {
        report(.waiting)
        let first = try await ticket("iBSS")
        report(.sendingFirstLoader)
        try upload("iBEC", as: nil, ticket: first)
        _ = command("go", request: 1)
        _ = port.write(type: 0x21, request: 1, value: 0, index: 0, Data())
        try await Task.sleep(nanoseconds: 500_000_000)
        let second = try await ticket("iBEC")
        for p in BootFiles.payloads {
            report(.sending(p.component))
            try upload(p.component, as: p.type, ticket: second)
            if p.command == "bootx" {
                _ = port.write(type: 0x21, request: 1, value: 0, index: 0, Data())
                _ = command("setenv boot-args \(bootArguments)")
                report(.startingKernel)
                _ = command("bootx", request: 1)
            } else {
                guard command(p.command) >= 0 else { throw KitError("iBEC refused \(p.component): its log says why.") }
            }
        }
        report(.handedOver)
    }
}
