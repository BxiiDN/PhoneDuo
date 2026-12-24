import Foundation
import PhoneDuoKit
import SwiftUI

extension HostPhone {
    /// The iPhone this is running on.
    static let this = HostPhone(identifier: HengeLog.deviceModel, memoryBytes: ProcessInfo.processInfo.physicalMemory)
}

/// What is kept on this device: firmware versions and virtual iPhones.
@MainActor
final class Library: ObservableObject {
    static let shared = Library()

    nonisolated static let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
    let firmware = FirmwareStore(root: Library.documents.appendingPathComponent("Firmware", isDirectory: true))
    let phones = PhoneStore(root: Library.documents.appendingPathComponent("Phones", isDirectory: true))

    @Published private(set) var versions: [FirmwareStore.Installed] = []
    @Published private(set) var all: [VirtualPhone] = []
    /// What each phone's files take up, and what is free.
    @Published private(set) var used: [UUID: Int64] = [:]
    @Published private(set) var free: Int64 = 0

    // An install under way.
    @Published private(set) var installing: String?
    @Published private(set) var progress = 0.0
    @Published private(set) var detail = ""
    @Published var problem: String?
    private var installTask: Task<Void, Never>?

    func reload() {
        let firmware = firmware, phones = phones
        Task {
            let found = await Task.detached(priority: .userInitiated) { () -> ([FirmwareStore.Installed], [VirtualPhone], [UUID: Int64], Int64) in
                Library.keepOutOfBackups()
                let p = phones.all()
                let values = try? Library.documents.resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey])
                return (firmware.all(), p, Dictionary(uniqueKeysWithValues: p.map { ($0.id, phones.usedBytes($0)) }),
                        values?.volumeAvailableCapacityForImportantUsage ?? 0)
            }.value
            (versions, all, used, free) = found
        }
    }

    /// Disks and firmware can be fetched or made again, and are too big for iCloud backups.
    nonisolated private static func keepOutOfBackups() {
        for name in ["Firmware", "Phones"] {
            var url = documents.appendingPathComponent(name, isDirectory: true)
            try? FileManager.default.createDirectory(at: url, withIntermediateDirectories: true)
            var values = URLResourceValues()
            values.isExcludedFromBackup = true
            try? url.setResourceValues(values)
        }
    }

    // MARK: Firmware

    var startable: [FirmwareStore.Installed] { versions.filter { $0.ready && $0.report.verdict == .startsRestoreSystem } }
    func version(_ build: String) -> FirmwareStore.Installed? { versions.first { $0.id == build } }

    func install(_ item: Firmware) { install(item.name, HTTPSource(item.url)) }

    /// An IPSW from Files, read where it is: nothing copies the whole of it.
    func install(file url: URL) {
        let scoped = url.startAccessingSecurityScopedResource()
        install(url.lastPathComponent, FileSource(url)) { if scoped { url.stopAccessingSecurityScopedResource() } }
    }

    private func install(_ name: String, _ source: ByteSource, finally: @escaping () -> Void = {}) {
        guard installing == nil else { return finally() }
        installing = name
        progress = 0
        detail = "Reading the image's manifest…"
        let store = firmware
        HengeLog.log("firmware", "installing \(name)")
        installTask = Task {
            do {
                let done = try await store.install(source) { have, total in
                    Task { @MainActor in
                        guard Library.shared.installing != nil, total > 0 else { return }
                        Library.shared.progress = Double(have) / Double(total)
                        Library.shared.detail = "\(ByteText.string(have)) of \(ByteText.string(total))"
                    }
                }
                HengeLog.log("firmware", "\(done.id): \(done.report.verdict), \(done.bytes) bytes kept")
            } catch {
                HengeLog.log("firmware", "install failed: \(error.localizedDescription)")
                if !Task.isCancelled { problem = error.localizedDescription }
            }
            finally()
            installing = nil
            reload()
        }
    }

    /// Files already whole stay, so the next try goes on from there.
    func cancelInstall() { installTask?.cancel() }

    func removeFirmware(_ build: String) { attempt { try firmware.remove(build) } }

    /// Whether every file still has the digest Apple's manifest gives it.
    func verify(_ build: String) async -> String {
        let store = firmware
        return await Task.detached(priority: .userInitiated) {
            do {
                let bad = try store.verify(build)
                return bad.isEmpty ? "Every file matches Apple's manifest." : "Damaged: \(bad.joined(separator: ", ")). Remove this version and install it again."
            } catch { return error.localizedDescription }
        }.value
    }

    // MARK: Phones

    @discardableResult
    func create(_ phone: VirtualPhone) -> Bool { attempt { try phones.create(phone) } }
    func save(_ phone: VirtualPhone) { attempt { try phones.save(phone) } }
    func delete(_ phone: VirtualPhone) { attempt { try phones.delete(phone) } }
    func erase(_ phone: VirtualPhone) { attempt { try phones.erase(phone) } }
    func grow(_ phone: VirtualPhone, toGB: Int) { attempt { _ = try phones.grow(phone, toGB: toGB) } }

    @discardableResult
    private func attempt(_ work: () throws -> Void) -> Bool {
        defer { reload() }
        do { try work(); return true } catch {
            HengeLog.log("library", error.localizedDescription)
            problem = error.localizedDescription
            return false
        }
    }
}
