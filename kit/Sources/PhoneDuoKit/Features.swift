import Foundation

/// What works, said once: the app's status screen shows this list, and a test holds docs/STATUS.md to it.
public struct Feature: Identifiable, Equatable, Sendable {
    public enum Status: String, CaseIterable, Sendable {
        /// Written. Not yet run where it is meant to run.
        case implemented
        /// Seen to work, by automated tests or a real run; `evidence` says which and where.
        case tested
        /// Runs in part, or its result is not settled.
        case experimental
        /// Cannot be done now, for a reason outside this project's code or far beyond it.
        case blocked
        case notImplemented = "not implemented"
    }
    public let id: String
    public let area: String
    public let name: String
    public let status: Status
    public let evidence: String

    init(_ id: String, _ area: String, _ name: String, _ status: Status, _ evidence: String) {
        (self.id, self.area, self.name, self.status, self.evidence) = (id, area, name, status, evidence)
    }

    public static let all: [Feature] = [
        Feature("cpu", "Engine", "ARM64 CPU, JIT and MMU", .tested, "Automated tests on Linux arm64, native and under qemu. Runs Apple's iOS 26.1 restore system there."),
        Feature("gxf", "Engine", "Guarded execution (GXF, SPRR)", .tested, "Automated tests, and Apple's SPTM and TXM run on it. Partly inferred from how the SPTM behaves."),
        Feature("smp", "Engine", "More than one CPU", .experimental, "iOS's kernel ran on 2 and on 4 CPUs without a panic, on Linux, once each. The restore service was only confirmed on one."),
        Feature("sep", "Engine", "Secure Enclave", .notImplemented, "Only a mailbox that answers iBoot's four boot-time requests. The virtual board's sepOS is not encrypted and its first code runs on the engine, but its boot ROM's part and its devices are missing."),
        Feature("network", "Engine", "Network", .implemented, "The virtio network card and NAT of Henge. Not yet seen in use by iOS."),
        Feature("restore-boot", "Firmware", "Start iOS 26.1's restore system", .tested, "Apple's unmodified, signed firmware reached the kernel, launchd and the restore service, on Linux. Not yet on an iPhone."),
        Feature("install", "Firmware", "Install iOS onto the virtual disk", .notImplemented, "Tried on Linux only: Apple's restore starts, finds the disk, and stops where it loads the Secure Enclave's system. Nothing is written yet."),
        Feature("home-screen", "Firmware", "iOS with its Home Screen", .blocked, "Apple signs only a server system without a Home Screen for the virtual board. iOS for a real iPhone would run here only with its signature checks patched out, which this app does not do."),
        Feature("duo-firmware", "Firmware", "Start the real iPhone Duo's firmware", .blocked, "It is built for the T8160 chip: its interrupt controller, GPU, display, storage and Secure Enclave are not here."),
        Feature("inspect", "Firmware", "Look into an IPSW", .tested, "Automated tests, and tried on Apple's live images for iPhone Duo, the virtual iPhone and a Mac."),
        Feature("firmware-installer", "App", "Firmware installer", .implemented, "The code under it is tested on Linux against Apple's servers. The screen has not run on an iPhone."),
        Feature("firmware-versions", "App", "Firmware version manager", .implemented, "Storage logic has automated tests. The screen has not run on an iPhone."),
        Feature("phones", "App", "Virtual iPhone manager", .implemented, "Storage logic has automated tests. The screen has not run on an iPhone."),
        Feature("power", "App", "Boot and shutdown", .implemented, "The boot sequence is tested on Linux. Pause and stop have not run on an iPhone."),
        Feature("storage", "App", "Virtual storage manager", .implemented, "Create, erase, grow and measure have automated tests. The screen has not run on an iPhone."),
        Feature("performance", "App", "Performance settings", .implemented, "Henge's engine settings. Their effect on iOS as a guest is not measured."),
        Feature("gpu", "App", "GPU settings and Metal display", .experimental, "Henge's paravirtual GPU draws macOS. iOS has not been seen to draw on it: the screen stays black."),
        Feature("touch", "App", "Touch and keyboard input", .experimental, "A virtual multitouch touchscreen (a direct protocol-B digitizer) now exists and is tested at the device level; no guest UI has been driven by it yet. Off unless HV_TOUCH is set. The kernel also finds Henge's USB keyboard and trackpad."),
        Feature("jit", "App", "JIT management", .implemented, "Taken from Henge, where it works on iPhones. Not yet run in this app."),
        Feature("logs", "App", "System logs", .implemented, "The kernel log reader is tested, also on real guest memory. The screen has not run on an iPhone."),
    ]
}
