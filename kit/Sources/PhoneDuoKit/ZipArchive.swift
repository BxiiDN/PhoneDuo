import CZlib
import Foundation

/// The files of an IPSW (a ZIP, with the 64-bit extensions), read piece by piece from a file or from Apple's server.
public struct ZipArchive: Sendable {
    public struct Entry: Sendable, Equatable {
        public let name: String
        public let method: Int       // 0 stored, 8 deflate
        public let packedSize: UInt64
        public let size: UInt64
        let header: UInt64
        let crc: UInt32
    }

    public let source: ByteSource
    public let entries: [String: Entry]

    public init(_ source: ByteSource) async throws {
        self.source = source
        let total = try await source.size()
        let tailLength = Int(min(total, 65_536 + 22 + 76))
        let tail = try await source.read(total - UInt64(tailLength), tailLength)
        guard let end = Self.lastIndex(of: [0x50, 0x4b, 5, 6], in: tail), tail.count - end >= 22 else { throw KitError("This isn't an IPSW: it has no ZIP directory.") }
        var count = UInt64(tail.le16(end + 10)), length = tail.le32(end + 12), offset = tail.le32(end + 16)
        if count == 0xffff || length == 0xffff_ffff || offset == 0xffff_ffff {
            // The locator before it says where the 64-bit record is.
            guard end >= 20, tail.le32(end - 20) == 0x0706_4b50 else { throw KitError("The IPSW's ZIP directory is damaged.") }
            let at = tail.le64(end - 20 + 8)
            guard at < total, total - at >= 56 else { throw KitError("The IPSW's ZIP directory is damaged.") }
            let record = try await source.read(at, 56)
            guard record.le32(0) == 0x0606_4b50 else { throw KitError("The IPSW's ZIP directory is damaged.") }
            count = record.le64(32); length = record.le64(40); offset = record.le64(48)
        }
        guard length <= 64 << 20, offset <= total, length <= total - offset, count <= 100_000 else { throw KitError("The IPSW's ZIP directory is damaged.") }
        entries = try Self.parse(try await source.read(offset, Int(length)), total: total)
    }

    static func lastIndex(of mark: [UInt8], in d: Data) -> Int? {
        guard d.count >= mark.count else { return nil }
        return stride(from: d.count - mark.count, through: 0, by: -1).first { at in mark.indices.allSatisfy { d.byte(at + $0) == mark[$0] } }
    }

    static func parse(_ d: Data, total: UInt64) throws -> [String: Entry] {
        var found: [String: Entry] = [:], p = 0
        while p + 46 <= d.count, d.le32(p) == 0x0201_4b50 {
            let nameLength = d.le16(p + 28), extraLength = d.le16(p + 30), commentLength = d.le16(p + 32)
            guard let name = d.part(p + 46, nameLength), let extra = d.part(p + 46 + nameLength, extraLength) else { throw KitError("The IPSW's ZIP directory is damaged.") }
            var packed = d.le32(p + 20), size = d.le32(p + 24), header = d.le32(p + 42)
            var q = 0
            while q + 4 <= extra.count {
                let id = extra.le16(q), n = extra.le16(q + 2)
                if id == 1, let wide = extra.part(q + 4, n) {
                    var r = 0
                    for field in [\Sizes.size, \Sizes.packed, \Sizes.header] {
                        var box = Sizes(size: size, packed: packed, header: header)
                        guard box[keyPath: field] == 0xffff_ffff, r + 8 <= wide.count else { continue }
                        box[keyPath: field] = wide.le64(r)
                        r += 8
                        (size, packed, header) = (box.size, box.packed, box.header)
                    }
                }
                q += 4 + n
            }
            guard header < total, packed <= total - header else { throw KitError("The IPSW's ZIP directory is damaged.") }
            let text = String(decoding: name, as: UTF8.self)
            found[text] = Entry(name: text, method: d.le16(p + 10), packedSize: packed, size: size, header: header, crc: UInt32(d.le32(p + 16)))
            p += 46 + nameLength + extraLength + commentLength
        }
        guard !found.isEmpty else { throw KitError("The IPSW holds no files.") }
        return found
    }

    /// The three fields the 64-bit extra record can widen, in the order it holds them.
    struct Sizes { var size, packed, header: UInt64 }

    /// A small file, whole.
    public func data(_ name: String, limit: Int = 512 << 20) async throws -> Data {
        var out = Data()
        try await extract(name) { chunk, _ in
            out.append(chunk)
            if out.count > limit { throw KitError("\(name) is larger than expected.") }
        }
        return out
    }

    /// Hands over a file's contents in order, and checks them against the archive's checksum.
    public func extract(_ name: String, _ sink: (Data, Entry) async throws -> Void) async throws {
        guard let e = entries[name] else { throw KitError("The IPSW has no \(name).") }
        let local = try await source.read(e.header, 30)
        guard local.le32(0) == 0x0403_4b50 else { throw KitError("\(name) isn't where the IPSW says it is.") }
        var at = e.header + 30 + UInt64(local.le16(26) + local.le16(28)), left = e.packedSize
        guard e.method == 0 || e.method == 8 else { throw KitError("\(name) is compressed in a way iPhone Duo doesn't know (\(e.method)).") }
        let inflater = e.method == 8 ? try Inflater() : nil
        var crc = crc32(0, nil, 0), made: UInt64 = 0
        while left > 0 {
            try Task.checkCancellation()
            let n = Int(min(left, 8 << 20))
            let packed = try await source.read(at, n)
            at += UInt64(n); left -= UInt64(n)
            for chunk in try inflater?.push(packed) ?? [packed] {
                crc = chunk.withUnsafeBytes { crc32(crc, $0.bindMemory(to: UInt8.self).baseAddress, uInt(chunk.count)) }
                made += UInt64(chunk.count)
                guard made <= e.size else { throw KitError("\(name) is damaged.") }
                try await sink(chunk, e)
            }
        }
        guard made == e.size, UInt32(truncatingIfNeeded: crc) == e.crc else { throw KitError("\(name) is damaged: its checksum is wrong.") }
    }
}

/// Raw deflate, a piece at a time.
final class Inflater {
    private var z = z_stream()

    init() throws {
        guard inflateInit2_(&z, -15, ZLIB_VERSION, Int32(MemoryLayout<z_stream>.size)) == Z_OK else { throw KitError("Cannot start zlib.") }
    }
    deinit { inflateEnd(&z) }

    func push(_ d: Data) throws -> [Data] {
        var input = [UInt8](d), out: [Data] = [], buffer = [UInt8](repeating: 0, count: 1 << 20), bad = false
        input.withUnsafeMutableBufferPointer { i in
            z.next_in = i.baseAddress
            z.avail_in = uInt(i.count)
            while true {
                let r = buffer.withUnsafeMutableBufferPointer { b -> Int32 in
                    z.next_out = b.baseAddress
                    z.avail_out = uInt(b.count)
                    return inflate(&z, Z_NO_FLUSH)
                }
                let n = buffer.count - Int(z.avail_out)
                if n > 0 { out.append(Data(buffer[0..<n])) }
                if r == Z_STREAM_END || r == Z_BUF_ERROR { break }
                if r != Z_OK { bad = true; break }
                if z.avail_in == 0 && z.avail_out > 0 { break }
            }
            z.next_in = nil
            z.avail_in = 0
        }
        if bad { throw KitError("The compressed data is damaged.") }
        return out
    }
}
