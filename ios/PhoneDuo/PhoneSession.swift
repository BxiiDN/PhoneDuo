import Foundation
import PhoneDuoKit
import SwiftUI

/// The one virtual iPhone that runs: starting it, taking it through its boot, watching it, stopping it.
/// Everything it says about the guest comes from the guest: iBoot's answers on USB and the kernel's own log.
@MainActor
final class PhoneSession: ObservableObject {
    static let shared = PhoneSession()

    enum Power: Equatable { case off, starting, running, paused, stopping }

    @Published private(set) var phone: VirtualPhone?
    @Published private(set) var power = Power.off
    /// What the boot is doing now, until it has handed over to the kernel.
    @Published private(set) var step = ""
    @Published private(set) var furthest: Milestone?
    @Published private(set) var problem: String?
    /// How the last run ended.
    @Published private(set) var ending: String?
    @Published private(set) var kernelLog = ""
    @Published private(set) var startedAt: Date?

    struct Figures: Equatable {
        var cpusOn = 0, blocksPerSecond = 0.0, frames: UInt64 = 0, sent: UInt64 = 0, received: UInt64 = 0
        var inProgram = false, enclaveUnanswered: UInt64 = 0
    }
    @Published private(set) var figures = Figures()

    private var boot: Task<Void, Never>?
    private var watch: Task<Void, Never>?

    var isOn: Bool { power != .off }
    func isCurrent(_ p: VirtualPhone) -> Bool { isOn && phone?.id == p.id }

    // MARK: Starting

    /// Why it cannot start now, or nil.
    func obstacle(_ p: VirtualPhone) -> String? {
        if isOn { return phone?.id == p.id ? "It is already on." : "\(phone?.name ?? "Another iPhone") is on. One runs at a time." }
        if HostPhone.this.tooOld { return "\(HostPhone.this.name) is too old: the engine needs an iPhone 12 or later." }
        guard let version = Library.shared.version(p.firmware) else { return "Its firmware, \(p.firmware), isn't on this device." }
        guard version.report.verdict == .startsRestoreSystem else { return "Its firmware can't start here: it isn't made for a virtual iPhone." }
        guard version.ready else { return "Its firmware isn't complete. Install \(p.firmware) again." }
        if !JITBootstrap.ready { return "JIT is off." }
        return nil
    }

    func start(_ p: VirtualPhone) {
        if !JITBootstrap.ready { JITBootstrap.prewarm() }
        if let why = obstacle(p) {
            problem = why
            return
        }
        var p = p
        p.lastStarted = Date()
        Library.shared.save(p)
        (phone, power, step, furthest, problem, ending, kernelLog, startedAt, figures) = (p, .starting, "Building the machine", nil, nil, nil, "", Date(), Figures())
        EngineTuning.apply()
        GPUSettings.apply()
        UIApplication.shared.isIdleTimerDisabled = true
        HengeLog.log("session", "starting \(p.firmware): \(p.cpus) CPU, \(p.memoryMB) MB, \(p.diskGB) GB disk, network \(p.network ? "on" : "off")")

        let folder = Library.shared.firmware.folder(p.firmware), store = Library.shared.phones
        let phone = p
        boot = Task {
            do {
                let files = try await Task.detached(priority: .userInitiated) { () -> BootFiles in
                    let files = try BootFiles(try BuildManifest(try Data(contentsOf: folder.appendingPathComponent("BuildManifest.plist"))))
                    try Self.build(phone, firstStage: try BootFiles.firstStage(in: folder), disk: store.disk(phone), aux: store.aux(phone))
                    return files
                }.value
                power = .running
                watchGuest()
                // Off the main actor by itself, and stopped with this task.
                try await BootChain(port: BridgePort(), files: files, folder: folder, ecid: phone.ecid) { stage in
                    Task { @MainActor in PhoneSession.shared.reached(stage) }
                }.run()
            } catch {
                guard power != .stopping, power != .off else { return }
                HengeLog.log("session", "boot stopped: \(error.localizedDescription)")
                problem = error.localizedDescription
                if henge_vm_state() == 1 { stop() } else if power == .starting { finished(nil) }
            }
        }
    }

    nonisolated private static func build(_ p: VirtualPhone, firstStage: Data, disk: URL, aux: URL) throws {
        var reason = [CChar](repeating: 0, count: 512)
        let r = firstStage.withUnsafeBytes { image in
            disk.path.withCString { d in
                aux.path.withCString { a in
                    var c = HengeVmConfig()
                    c.boot = image.baseAddress
                    c.boot_len = image.count
                    c.boot_address = BootFiles.firstStageAddress
                    c.boot_stack = BootFiles.firstStageStack
                    c.board_id = UInt32(VirtualBoard.vresearch101)
                    c.disk = d
                    c.aux = a
                    c.ecid = p.ecid
                    c.ram_mb = UInt64(p.memoryMB)
                    c.cpus = Int32(p.cpus)
                    c.network = p.network ? 1 : 0
                    c.sound = 0
                    return henge_vm_start(&c, &reason, reason.count)
                }
            }
        }
        if r != 0 { throw KitError(String(cString: reason)) }
    }

    private func reached(_ stage: BootChain.Stage) {
        guard isOn, power != .stopping else { return }
        HengeLog.log("session", "\(stage)")
        switch stage {
        case .waiting: step = "Waiting for iBSS"
        case .signing:
            step = "Asking Apple to sign the boot files"
            note(furthest == nil ? .firstLoader : .secondLoader)
        case .sendingFirstLoader: step = "Sending iBEC"
        case .sending(let part): step = "Sending \(Self.plain(part))"
        case .startingKernel: step = "Starting the kernel"
        case .handedOver:
            step = ""
            note(.handedToKernel)
        }
    }

    private static func plain(_ component: String) -> String {
        switch component {
        case "Ap,RestoreSecurePageTableMonitor": return "the page table monitor"
        case "Ap,RestoreTrustedExecutionMonitor": return "the execution monitor"
        case "RestoreTrustCache": return "the trust cache"
        case "RestoreRamDisk": return "the restore disk"
        case "RestoreDeviceTree": return "the device tree"
        case "RestoreSEP": return "the Secure Enclave image"
        case "RestoreKernelCache": return "the kernel"
        default: return component
        }
    }

    private func note(_ m: Milestone) {
        guard furthest.map({ $0 < m }) ?? true else { return }
        furthest = m
        HengeLog.log("session", "reached: \(m.title)")
        guard var p = phone, p.furthest.map({ $0 < m }) ?? true else { return }
        p.furthest = m
        phone = p
        Library.shared.save(p)
    }

    // MARK: Watching

    private func watchGuest() {
        watch?.cancel()
        watch = Task {
            var blocks = henge_vm_blocks(), at = Date()
            while !Task.isCancelled {
                try? await Task.sleep(nanoseconds: 1_000_000_000)
                let state = henge_vm_state()
                if state == 2 || state == 0 { return finished(state == 2 ? String(cString: henge_vm_exit_reason()) : nil) }
                guard state == 1 else { continue }
                let log = await Task.detached(priority: .utility) { Self.readKernelLog() }.value
                if !log.isEmpty, log != kernelLog {
                    kernelLog = log
                    if let m = Milestone.seen(in: log) { note(m) }
                    if let text = Milestone.panic(in: log) { problem = "The guest's kernel stopped itself: \(text)" }
                }
                let now = henge_vm_blocks(), time = Date()
                figures = Figures(cpusOn: Int(henge_vm_cpus_on()), blocksPerSecond: Double(now &- blocks) / max(time.timeIntervalSince(at), 0.001),
                                  frames: henge_vm_gpu_frames(), sent: henge_vm_net_frames(1), received: henge_vm_net_frames(0),
                                  inProgram: henge_vm_guest_el0() != 0, enclaveUnanswered: henge_vm_sep_unanswered())
                (blocks, at) = (now, time)
            }
        }
    }

    nonisolated private static func readKernelLog() -> String {
        var text = [CChar](repeating: 0, count: 1 << 18)
        return henge_vm_kernel_log(&text, text.count) > 0 ? String(cString: text) : ""
    }

    // MARK: Pausing and stopping

    func pause() {
        guard power == .running else { return }
        pausing = Task {
            let ok = await Task.detached { henge_vm_pause() == 0 }.value
            if ok, power == .running { power = .paused }
        }
    }

    /// iOS stops an app it can't see, and refuses it the GPU: pause first, and go on when it is back.
    private var pausedByLeaving = false
    private var pausing: Task<Void, Never>?
    func appLeft() {
        guard power == .running, step.isEmpty else { return }
        pausedByLeaving = true
        pause()
    }
    func appReturned() {
        guard pausedByLeaving else { return }
        pausedByLeaving = false
        Task {
            await pausing?.value // back before the pause was done
            resume()
        }
    }

    func resume() {
        guard power == .paused else { return }
        Task {
            let ok = await Task.detached { henge_vm_continue() == 0 }.value
            if ok, power == .paused { power = .running }
        }
    }

    /// Pulls the plug. The restore system has no shutdown to ask for.
    func stop() {
        guard power == .running || power == .paused else { return }
        power = .stopping
        boot?.cancel()
        HengeLog.log("session", "stopping")
        Task { await Task.detached { henge_vm_stop() }.value }
    }

    private func finished(_ reason: String?) {
        watch?.cancel()
        boot?.cancel()
        if let phone, !kernelLog.isEmpty { try? Data(kernelLog.utf8).write(to: Library.shared.phones.kernelLog(phone), options: .atomic) }
        if let reason {
            ending = reason == "stopped by host" ? "Turned off." : "It stopped: \(reason)."
            HengeLog.log("session", "ended: \(reason)")
        }
        (power, step, startedAt) = (.off, "", nil)
        UIApplication.shared.isIdleTimerDisabled = false
        Library.shared.reload()
    }
}

/// The boot's end of the machine's USB port. Its calls wait for the guest, so they never run on the main thread.
private final class BridgePort: RestorePort {
    func waitOnline() -> Bool { henge_usb_wait_online(3000) == 0 }
    func reset() { _ = henge_usb_reset() }
    func write(type: UInt8, request: UInt8, value: UInt16, index: UInt16, _ data: Data) -> Int {
        var bytes = [UInt8](data)
        return Int(henge_usb_control(type, request, value, index, &bytes, UInt16(bytes.count)))
    }
    func read(type: UInt8, request: UInt8, value: UInt16, index: UInt16, _ length: Int) -> Data? {
        var bytes = [UInt8](repeating: 0, count: length)
        let n = Int(henge_usb_control(type, request, value, index, &bytes, UInt16(length)))
        return n >= 0 ? Data(bytes.prefix(n)) : nil
    }
    func bulk(endpoint: UInt8, _ data: Data) -> Int {
        var bytes = [UInt8](data)
        return Int(henge_usb_bulk(endpoint, &bytes, UInt32(bytes.count)))
    }
}
