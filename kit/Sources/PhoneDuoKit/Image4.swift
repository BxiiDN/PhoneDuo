import Foundation
#if canImport(Compression)
import Compression
#endif

/// Apple's Image4 container, as far as handing files to iBoot needs it. Nothing here opens encrypted firmware.
public enum Image4 {
    public struct Payload: Equatable, Sendable {
        public let type: String         // "ibss", "krnl"...
        public let version: String
        public let data: Data           // as stored: maybe compressed, maybe encrypted
        public let encrypted: Bool      // it comes with a key bag only the device's own hardware opens
        public let compression: Int?    // 1 LZFSE
        public let unpackedSize: Int?
    }

    struct Node { let tag: UInt8; let start, body, end: Int }

    static func node(_ d: Data, _ at: Int, limit: Int) -> Node? {
        guard at + 2 <= limit else { return nil }
        let first = Int(d.byte(at + 1))
        guard first & 0x80 != 0 else { return at + 2 + first <= limit ? Node(tag: d.byte(at), start: at, body: at + 2, end: at + 2 + first) : nil }
        let n = first & 0x7f
        guard n >= 1, n <= 5, at + 2 + n <= limit else { return nil }
        let length = (0..<n).reduce(0) { $0 << 8 | Int(d.byte(at + 2 + $1)) }
        return length <= limit - (at + 2 + n) ? Node(tag: d.byte(at), start: at, body: at + 2 + n, end: at + 2 + n + length) : nil
    }

    static func children(_ d: Data, of parent: Node) throws -> [Node] {
        var out: [Node] = [], p = parent.body
        while p < parent.end {
            guard let n = node(d, p, limit: parent.end) else { throw KitError("The Image4 file is damaged.") }
            out.append(n)
            p = n.end
        }
        return out
    }

    public static func payload(_ d: Data) throws -> Payload {
        guard let root = node(d, 0, limit: d.count), root.tag == 0x30 else { throw KitError("This isn't an Image4 payload.") }
        let c = try children(d, of: root)
        func bytes(_ n: Node) -> Data { d.part(n.body, n.end - n.body) ?? Data() }
        func text(_ n: Node) -> String { String(decoding: bytes(n), as: UTF8.self) }
        guard c.count >= 4, c[0].tag == 0x16, text(c[0]) == "IM4P", c[1].tag == 0x16, c[3].tag == 0x04 else { throw KitError("This isn't an Image4 payload.") }
        var compression: Int?, unpacked: Int?, encrypted = false
        for n in c.dropFirst(4) {
            if n.tag == 0x04 { encrypted = true }
            if n.tag == 0x30 {
                let v = try children(d, of: n).filter { $0.tag == 2 }.map { bytes($0).reduce(0) { ($0 << 8 | Int($1)) & 0xff_ffff_ffff } }
                if v.count == 2 { (compression, unpacked) = (v[0], v[1]) }
            }
        }
        return Payload(type: text(c[1]), version: text(c[2]), data: bytes(c[3]), encrypted: encrypted, compression: compression, unpackedSize: unpacked)
    }

    /// A payload's contents, unpacked if it was LZFSE.
    public static func contents(_ p: Payload) throws -> Data {
        if p.encrypted { throw KitError("This firmware (\(p.type)) is encrypted for Apple's own hardware.") }
        guard p.data.prefix(3) == Data("bvx".utf8) else { return p.data }
        guard let size = p.unpackedSize, size > 0, size <= 512 << 20 else { throw KitError("This firmware (\(p.type)) doesn't say how large it is.") }
        return try unpackLZFSE(p.data, size: size)
    }

    static func unpackLZFSE(_ d: Data, size: Int) throws -> Data {
#if canImport(Compression)
        var out = Data(count: size)
        let n = out.withUnsafeMutableBytes { o in
            d.withUnsafeBytes { i in
                compression_decode_buffer(o.bindMemory(to: UInt8.self).baseAddress!, size, i.bindMemory(to: UInt8.self).baseAddress!, d.count, nil, COMPRESSION_LZFSE)
            }
        }
        guard n == size else { throw KitError("The firmware is damaged.") }
        return out
#else
        // No LZFSE in Foundation off Apple's systems: Apple's own open-source `lzfse` tool does it there.
        let dir = FileManager.default.temporaryDirectory.appendingPathComponent("phoneduo-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: dir) }
        let from = dir.appendingPathComponent("in"), to = dir.appendingPathComponent("out")
        try d.write(to: from)
        let p = Process()
        p.executableURL = URL(fileURLWithPath: ProcessInfo.processInfo.environment["LZFSE"] ?? "/usr/bin/lzfse")
        p.arguments = ["-decode", "-i", from.path, "-o", to.path]
        try p.run()
        p.waitUntilExit()
        guard p.terminationStatus == 0, let out = try? Data(contentsOf: to), out.count == size else { throw KitError("The firmware is damaged.") }
        return out
#endif
    }

    static func der(_ tag: UInt8, _ body: Data) -> Data {
        var out = Data([tag])
        if body.count < 128 { out.append(UInt8(body.count)) } else {
            var n = body.count, bytes: [UInt8] = []
            while n > 0 { bytes.insert(UInt8(n & 0xff), at: 0); n >>= 8 }
            out.append(0x80 | UInt8(bytes.count))
            out.append(contentsOf: bytes)
        }
        return out + body
    }

    /// A payload with the ticket Apple signed for this machine, as iBoot takes it. In a restore some files go under
    /// another name than the installed system's ("krnl" as "rkrn"); the ticket covers that name.
    public static func personalized(_ payload: Data, ticket: Data, as type: String? = nil) throws -> Data {
        var p = payload
        if let type {
            guard type.utf8.count == 4, let root = node(p, 0, limit: p.count) else { throw KitError("This isn't an Image4 payload.") }
            let c = try children(p, of: root)
            guard c.count > 1, c[1].end - c[1].body == 4 else { throw KitError("This isn't an Image4 payload.") }
            p.replaceSubrange(p.startIndex + c[1].body ..< p.startIndex + c[1].end, with: Data(type.utf8))
        }
        return der(0x30, der(0x16, Data("IMG4".utf8)) + p + der(0xa0, ticket))
    }
}
