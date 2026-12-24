import Foundation
#if canImport(CryptoKit)
import CryptoKit
#endif

/// The firmware versions kept on this device: one folder for each build, with Apple's manifest and, for one a virtual
/// iPhone can start, the ten files that takes, exactly as Apple ships them.
public struct FirmwareStore: Sendable {
    public let root: URL
    public init(root: URL) { self.root = root }

    public struct Installed: Identifiable, Equatable, Sendable {
        public var id: String { report.build }
        public let report: FirmwareReport
        /// Every file a start needs is here.
        public let ready: Bool
        public let bytes: Int64
    }

    public func folder(_ build: String) -> URL { root.appendingPathComponent(build, isDirectory: true) }

    static func safe(_ build: String) -> Bool { !build.isEmpty && build.utf8.count <= 32 && build.allSatisfy { $0.isASCII && ($0.isLetter || $0.isNumber) } }

    public func manifest(_ build: String) throws -> BuildManifest {
        guard Self.safe(build) else { throw KitError("\"\(build)\" is not a build number.") }
        return try BuildManifest(try Data(contentsOf: folder(build).appendingPathComponent("BuildManifest.plist")))
    }

    /// Newest build last.
    public func all() -> [Installed] {
        ((try? FileManager.default.contentsOfDirectory(atPath: root.path)) ?? []).compactMap { build in
            guard let m = try? manifest(build), m.build == build else { return nil }
            let ready = (try? BootFiles(m))?.isComplete(in: folder(build)) ?? false
            return Installed(report: FirmwareReport(m), ready: ready, bytes: PhoneStore.allocated(folder(build)))
        }.sorted { $0.id.compare($1.id, options: .numeric) == .orderedAscending }
    }

    /// Looks into an image and keeps what is of use here: the boot files of one that starts, the manifest alone of
    /// another iPhone's. Anything that is not iPhone firmware is refused. An unfinished fetch goes on where it stopped,
    /// file by file.
    public func install(_ source: ByteSource, progress: @escaping @Sendable (UInt64, UInt64) -> Void) async throws -> Installed {
        let (report, zip, manifest) = try await FirmwareReport.inspect(source)
        guard report.verdict != .notIPhone else { throw KitError(report.reasons.joined(separator: " ")) }
        guard Self.safe(report.build) else { throw KitError("The image names no usable build number.") }
        let dir = folder(report.build)
        if report.verdict == .startsRestoreSystem {
            try await BootFiles(manifest).fetch(from: zip, to: dir, progress: progress)
        } else {
            try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
            try await zip.data("BuildManifest.plist", limit: 64 << 20).write(to: dir.appendingPathComponent("BuildManifest.plist"), options: .atomic)
        }
        guard let done = all().first(where: { $0.id == report.build }) else { throw KitError("The firmware could not be read back.") }
        return done
    }

    public func remove(_ build: String) throws {
        guard Self.safe(build) else { throw KitError("\"\(build)\" is not a build number.") }
        try FileManager.default.removeItem(at: folder(build))
    }

    /// Checks each boot file against the SHA-384 digest in Apple's manifest. Returns the names of those that differ.
    public func verify(_ build: String) throws -> [String] {
        #if canImport(CryptoKit)
        let m = try manifest(build), files = try BootFiles(m)
        return try files.paths.keys.sorted().filter { name in
            guard let want = files.identity.components[name]?["Digest"] as? Data else { return true }
            let d = try Data(contentsOf: BootFiles.file(name, in: folder(build)), options: .mappedIfSafe)
            return want != Data(SHA384.hash(data: d))
        }
        #else
        throw KitError("Checking digests needs CryptoKit.")
        #endif
    }
}
