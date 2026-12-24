// phoneduo: the kit from the command line.
//   phoneduo inspect FILE-OR-URL
//   phoneduo fetch FILE-OR-URL FOLDER          the files a virtual iPhone's restore system needs
//   phoneduo ibss FOLDER OUT                   iBSS unpacked, for tools/boot_probe
//   phoneduo boot FOLDER SOCKET ECID           iBSS to the kernel, over boot_probe's --usb-socket
import Foundation
import PhoneDuoKit
#if canImport(Glibc)
import Glibc
#endif

setvbuf(stdout, nil, _IOLBF, 0)
let args = Array(CommandLine.arguments.dropFirst())
func source(_ s: String) -> ByteSource {
    s.hasPrefix("http") ? HTTPSource(URL(string: s)!) : FileSource(URL(fileURLWithPath: s))
}

/// boot_probe's socket: one request at a time (see usb_server there).
final class SocketPort: RestorePort {
    let fd: Int32
    init(_ path: String) throws {
#if canImport(Glibc)
        fd = socket(AF_UNIX, Int32(SOCK_STREAM.rawValue), 0)
#else
        fd = socket(AF_UNIX, SOCK_STREAM, 0)
#endif
        var a = sockaddr_un()
        a.sun_family = sa_family_t(AF_UNIX)
        withUnsafeMutableBytes(of: &a.sun_path) { p in for (i, b) in path.utf8.prefix(p.count - 1).enumerated() { p[i] = b } }
        for _ in 0..<100 {
            let r = withUnsafePointer(to: &a) { $0.withMemoryRebound(to: sockaddr.self, capacity: 1) { connect(fd, $0, socklen_t(MemoryLayout<sockaddr_un>.size)) } }
            if r == 0 { return }
            usleep(100_000)
        }
        throw KitError("Nothing listens on \(path).")
    }
    private func call(_ kind: UInt8, _ a: UInt8 = 0, _ b: UInt8 = 0, _ value: UInt16 = 0, _ index: UInt16 = 0, _ data: Data = Data(), length: Int? = nil) -> (Int, Data) {
        let n = UInt32(length ?? data.count)
        var q = Data([kind, a, b, UInt8(value & 255), UInt8(value >> 8), UInt8(index & 255), UInt8(index >> 8)])
        q.append(contentsOf: (0..<4).map { UInt8(n >> (8 * UInt32($0)) & 255) })
        q.append(data)
        var sent = 0
        q.withUnsafeBytes { p in while sent < p.count { let w = send(fd, p.baseAddress! + sent, p.count - sent, 0); if w <= 0 { break }; sent += w } }
        guard sent == q.count, let r = receive(4) else { return (-9, Data()) }
        let v = Int(Int32(bitPattern: r.enumerated().reduce(UInt32(0)) { $0 | UInt32($1.element) << (8 * UInt32($1.offset)) }))
        return (v, length != nil && v > 0 ? receive(v) ?? Data() : Data())
    }
    private func receive(_ n: Int) -> Data? {
        var out = [UInt8](repeating: 0, count: n), got = 0
        while got < n { let r = out.withUnsafeMutableBytes { recv(fd, $0.baseAddress! + got, n - got, 0) }; if r <= 0 { return nil }; got += r }
        return Data(out)
    }
    func waitOnline() -> Bool { call(2).0 >= 0 }
    func reset() { _ = call(3) }
    func write(type: UInt8, request: UInt8, value: UInt16, index: UInt16, _ data: Data) -> Int { call(0, type, request, value, index, data).0 }
    func read(type: UInt8, request: UInt8, value: UInt16, index: UInt16, _ length: Int) -> Data? {
        let (r, d) = call(0, type, request, value, index, length: length)
        return r >= 0 ? d : nil
    }
    func bulk(endpoint: UInt8, _ data: Data) -> Int { call(1, endpoint, data: data) }
    private func call(_ kind: UInt8, _ endpoint: UInt8, data: Data) -> Int { call(kind, endpoint, 0, 0, 0, data).0 }
}

do {
    switch (args.first, args.count) {
    case ("inspect", 2):
        let (r, zip, _) = try await FirmwareReport.inspect(source(args[1]))
        print("\(r.version) (\(r.build)) for \(r.products.joined(separator: ", ")); boards \(r.boards.joined(separator: ", ")); \(zip.entries.count) files")
        print("verdict: \(r.verdict)")
        r.reasons.forEach { print("  - \($0)") }
    case ("fetch", 3):
        let (_, zip, manifest) = try await FirmwareReport.inspect(source(args[1]))
        let files = try BootFiles(manifest)
        try await files.fetch(from: zip, to: URL(fileURLWithPath: args[2])) { done, total in print("\(done >> 20) of \(total >> 20) MB") }
    case ("ibss", 3):
        try BootFiles.firstStage(in: URL(fileURLWithPath: args[1])).write(to: URL(fileURLWithPath: args[2]))
    case ("boot", 4):
        let folder = URL(fileURLWithPath: args[1])
        let files = try BootFiles(BuildManifest(Data(contentsOf: folder.appendingPathComponent("BuildManifest.plist"))))
        guard let ecid = UInt64(args[3].replacingOccurrences(of: "0x", with: ""), radix: 16) else { throw KitError("The ECID is a hexadecimal number.") }
        let start = Date()
        try await BootChain(port: SocketPort(args[2]), files: files, folder: folder, ecid: ecid) { print(String(format: "%6.1f  ", Date().timeIntervalSince(start)) + "\($0)") }.run()
    default:
        print("usage: phoneduo inspect FILE-OR-URL | fetch FILE-OR-URL FOLDER | ibss FOLDER OUT | boot FOLDER SOCKET ECID")
        exit(2)
    }
} catch {
    print("failed: \(error.localizedDescription)")
    exit(1)
}
