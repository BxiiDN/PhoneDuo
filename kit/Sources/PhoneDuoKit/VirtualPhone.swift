import Foundation

/// A virtual iPhone: its settings, kept as phone.json in a folder of its own beside its disk.
public struct VirtualPhone: Codable, Identifiable, Hashable, Sendable {
    public var id: UUID
    public var name: String
    /// The machine's identity, made up when it is created. Apple's signing server signs its boot files for this number.
    public let ecid: UInt64
    /// The build of the firmware it starts.
    public var firmware: String
    public var memoryMB: Int
    public var cpus: Int
    public var diskGB: Int
    public var network: Bool
    public var created: Date
    public var lastStarted: Date?
    /// The furthest any run of it got, as seen in the guest's own log.
    public var furthest: Milestone?

    /// Below 1.5 GB Apple's first boot stage does not start.
    public static let memoryChoices = [1536, 2048, 3072, 4096]
    /// "1.5 GB"
    public static func memoryText(_ mb: Int) -> String { (mb % 1024 == 0 ? "\(mb / 1024)" : String(format: "%.1f", Double(mb) / 1024)) + " GB" }
    public static let diskChoices = [16, 32, 64, 128]
    public static let cpuChoices = [1, 2, 4]

    public init(name: String, firmware: String, memoryMB: Int = 2048, cpus: Int = 1, diskGB: Int = 32, network: Bool = true,
                ecid: UInt64 = .random(in: 1 << 40 ..< 1 << 52), created: Date = Date()) {
        id = UUID()
        (self.name, self.firmware, self.ecid, self.created, self.network) = (name, firmware, ecid, created, network)
        self.memoryMB = Self.memoryChoices.contains(memoryMB) ? memoryMB : 2048
        self.cpus = Self.cpuChoices.contains(cpus) ? cpus : 1
        self.diskGB = max(1, diskGB)
    }
}

/// The virtual iPhones on this device.
public struct PhoneStore: Sendable {
    public let root: URL
    public init(root: URL) { self.root = root }

    public func folder(_ phone: VirtualPhone) -> URL { root.appendingPathComponent(phone.id.uuidString, isDirectory: true) }
    public func disk(_ phone: VirtualPhone) -> URL { folder(phone).appendingPathComponent("disk.img") }
    public func aux(_ phone: VirtualPhone) -> URL { folder(phone).appendingPathComponent("aux.img") }
    public func kernelLog(_ phone: VirtualPhone) -> URL { folder(phone).appendingPathComponent("kernel.log") }
    private func settings(_ phone: VirtualPhone) -> URL { folder(phone).appendingPathComponent("phone.json") }

    /// Oldest first. A folder that holds no readable phone.json is left alone and not listed.
    public func all() -> [VirtualPhone] {
        let names = (try? FileManager.default.contentsOfDirectory(atPath: root.path)) ?? []
        return names.compactMap { name in
            guard let id = UUID(uuidString: name),
                  let data = try? Data(contentsOf: root.appendingPathComponent(name).appendingPathComponent("phone.json")),
                  let phone = try? JSONDecoder().decode(VirtualPhone.self, from: data), phone.id == id else { return nil }
            return phone
        }.sorted { ($0.created, $0.id.uuidString) < ($1.created, $1.id.uuidString) }
    }

    /// Makes the folder, a blank disk and blank auxiliary storage. Nothing is left behind if that fails.
    public func create(_ phone: VirtualPhone) throws {
        let dir = folder(phone), fm = FileManager.default
        guard !fm.fileExists(atPath: dir.path) else { throw KitError("There is already a virtual iPhone with this identity.") }
        try fm.createDirectory(at: dir, withIntermediateDirectories: true)
        do {
            try Self.blank(disk(phone), bytes: UInt64(phone.diskGB) << 30)
            try eraseAux(phone)
            try save(phone)
        } catch {
            try? fm.removeItem(at: dir)
            throw error
        }
    }

    public func save(_ phone: VirtualPhone) throws {
        let e = JSONEncoder()
        e.outputFormatting = [.prettyPrinted, .sortedKeys]
        try e.encode(phone).write(to: settings(phone), options: .atomic)
    }

    public func delete(_ phone: VirtualPhone) throws { try FileManager.default.removeItem(at: folder(phone)) }

    /// A blank disk and blank auxiliary storage again; the identity and settings stay.
    public func erase(_ phone: VirtualPhone) throws {
        try Self.blank(disk(phone), bytes: UInt64(phone.diskGB) << 30)
        try eraseAux(phone)
    }

    /// Makes the disk bigger. It never shrinks: what lies past the new end would be gone.
    public func grow(_ phone: VirtualPhone, toGB: Int) throws -> VirtualPhone {
        guard toGB > phone.diskGB else { throw KitError("A disk can only be made bigger.") }
        let h = try FileHandle(forWritingTo: disk(phone))
        defer { try? h.close() }
        try h.truncate(atOffset: UInt64(toGB) << 30)
        var p = phone
        p.diskGB = toGB
        try save(p)
        return p
    }

    /// What the phone's files take up on this device now (a blank disk takes almost nothing).
    public func usedBytes(_ phone: VirtualPhone) -> Int64 { Self.allocated(folder(phone)) }

    private func eraseAux(_ phone: VirtualPhone) throws {
        // A 64-byte header and 32 MB + 16 KB in all, as Virtualization.framework makes for a new machine.
        let header: [UInt8] = [0xa5, 0xd5, 0xb3, 0xfe, 0x97, 0xad, 0x1d, 0x27, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0]
        try Self.blank(aux(phone), bytes: 33_570_816, header: Data(header))
    }

    static func blank(_ url: URL, bytes: UInt64, header: Data = Data()) throws {
        try? FileManager.default.removeItem(at: url)
        guard FileManager.default.createFile(atPath: url.path, contents: header) else { throw KitError("Cannot write \(url.lastPathComponent). Is the device full?") }
        let h = try FileHandle(forWritingTo: url)
        defer { try? h.close() }
        try h.truncate(atOffset: bytes)
    }

    /// Bytes a file or folder occupies, holes left out.
    public static func allocated(_ url: URL) -> Int64 {
        var st = stat()
        guard lstat(url.path, &st) == 0 else { return 0 }
        var n = Int64(st.st_blocks) * 512
        if st.st_mode & S_IFMT == S_IFDIR {
            for name in (try? FileManager.default.contentsOfDirectory(atPath: url.path)) ?? [] { n += allocated(url.appendingPathComponent(name)) }
        }
        return n
    }
}
