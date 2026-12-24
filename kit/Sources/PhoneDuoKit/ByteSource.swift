import Foundation
#if canImport(FoundationNetworking)
import FoundationNetworking
#endif

/// Something that says why it failed in words a person can use.
public struct KitError: LocalizedError, Equatable {
    public let text: String
    public init(_ text: String) { self.text = text }
    public var errorDescription: String? { text }
}

/// A file or a web address read in pieces: a restore image is 10 GB or more and what is needed of it is not.
public protocol ByteSource: Sendable {
    func size() async throws -> UInt64
    func read(_ offset: UInt64, _ count: Int) async throws -> Data
}

public struct FileSource: ByteSource {
    let url: URL
    public init(_ url: URL) { self.url = url }

    public func size() async throws -> UInt64 {
        guard let n = try FileManager.default.attributesOfItem(atPath: url.path)[.size] as? NSNumber else { throw KitError("\(url.lastPathComponent) has no size.") }
        return n.uint64Value
    }

    public func read(_ offset: UInt64, _ count: Int) async throws -> Data {
        let h = try FileHandle(forReadingFrom: url)
        defer { try? h.close() }
        try h.seek(toOffset: offset)
        let d = try h.read(upToCount: count) ?? Data()
        guard d.count == count else { throw KitError("\(url.lastPathComponent) ends too early.") }
        return d
    }
}

public struct HTTPSource: ByteSource {
    public let url: URL
    public init(_ url: URL) { self.url = url }

    public func size() async throws -> UInt64 {
        let (_, response) = try await fetch(0, 1)
        // Content-Range: bytes 0-0/14257948877
        guard let range = response.value(forHTTPHeaderField: "Content-Range"), let total = range.split(separator: "/").last.flatMap({ UInt64($0) }) else {
            throw KitError("\(url.host ?? "The server") doesn't say how large the file is.")
        }
        return total
    }

    public func read(_ offset: UInt64, _ count: Int) async throws -> Data {
        guard count > 0 else { return Data() }
        return try await fetch(offset, count).0
    }

    private func fetch(_ offset: UInt64, _ count: Int) async throws -> (Data, HTTPURLResponse) {
        var request = URLRequest(url: url)
        request.setValue("bytes=\(offset)-\(offset + UInt64(count) - 1)", forHTTPHeaderField: "Range")
        request.timeoutInterval = 60
        var last: Error = KitError("No answer from \(url.host ?? "the server").")
        for attempt in 0..<4 {
            if attempt > 0 { try await Task.sleep(nanoseconds: UInt64(attempt) * 1_000_000_000) }
            do {
                let (data, response) = try await URLSession.shared.data(for: request)
                guard let http = response as? HTTPURLResponse else { continue }
                if http.statusCode == 206, data.count == count { return (data, http) }
                last = KitError("\(url.host ?? "The server") answered \(http.statusCode) with \(data.count) of \(count) bytes.")
                if http.statusCode == 404 || http.statusCode == 403 { break }
            } catch is CancellationError {
                throw CancellationError()
            } catch {
                last = error
            }
        }
        throw last
    }
}

extension Data {
    /// Little-endian integers at an offset from the start (a slice's indices do not start at 0). 0 past the end.
    func le16(_ at: Int) -> Int { Int(byte(at)) | Int(byte(at + 1)) << 8 }
    func le32(_ at: Int) -> UInt64 { UInt64(le16(at)) | UInt64(le16(at + 2)) << 16 }
    func le64(_ at: Int) -> UInt64 { le32(at) | le32(at + 4) << 32 }
    func byte(_ at: Int) -> UInt8 { at >= 0 && at < count ? self[startIndex + at] : 0 }
    func part(_ at: Int, _ n: Int) -> Data? {
        guard at >= 0, n >= 0, at <= count, n <= count - at else { return nil }
        return subdata(in: startIndex + at ..< startIndex + at + n)
    }
}
