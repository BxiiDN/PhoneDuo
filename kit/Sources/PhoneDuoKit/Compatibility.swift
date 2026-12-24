import Foundation

/// The virtual iPhone this engine builds: Apple's own virtual research iPhone, whose hardware (virtio, GICv3, a PL011
/// UART) is what the engine has. The names are Apple's.
public enum VirtualBoard {
    public static let chipID = 0xfe01
    public static let vresearch101 = 0x90
    public static let vphone600 = 0x91
}

/// What an IPSW is, and how far a virtual iPhone gets with it. Made from the image's own manifest.
public struct FirmwareReport: Equatable, Sendable {
    public enum Verdict: Equatable, Sendable {
        /// Apple's virtual iPhone: its restore system starts (kernel, launchd and the restore service run).
        case startsRestoreSystem
        /// Made for the virtual iPhone, but Apple's signing server refuses it.
        case notSigned
        /// A real iPhone's firmware: it is right for the project and cannot start on this engine.
        case realHardware
        /// Not iPhone firmware. iPhone Duo doesn't take it.
        case notIPhone
    }

    public let version, build: String
    public let products: [String]
    public let boards: [String]
    public let verdict: Verdict
    public let reasons: [String]

    public init(_ m: BuildManifest) {
        version = m.version
        build = m.build
        boards = Array(Set(m.identities.map(\.deviceClass))).sorted()
        let phones = m.productTypes.filter { $0.hasPrefix("iPhone") }
        products = phones.isEmpty ? m.productTypes : phones
        let virtual = m.identities.filter { $0.chipID == VirtualBoard.chipID }
        if phones.isEmpty {
            verdict = .notIPhone
            let what = m.productTypes.contains { $0.hasPrefix("iPad") } ? "iPad" : m.productTypes.contains { $0.contains("Mac") } ? "Mac" : "another device"
            reasons = ["This image is for \(what), and iPhone Duo runs iPhone firmware only."]
        } else if virtual.contains(where: { $0.boardID == VirtualBoard.vresearch101 }) {
            verdict = .startsRestoreSystem
            reasons = ["It is made for Apple's virtual iPhone, and Apple signs it for a virtual machine.",
                       "What has been seen to work: iBoot, the page table monitor, the kernel, launchd and the restore service. Installing iOS onto the virtual disk has not."]
        } else if !virtual.isEmpty {
            verdict = .notSigned
            reasons = ["It is made for Apple's virtual iPhone, but Apple's signing server answers that the device isn't eligible (status 94)."]
        } else {
            verdict = .realHardware
            let chips = Set(m.identities.map(\.chipID)).sorted().map { String(format: "0x%04X", $0) }.joined(separator: ", ")
            var why = ["Its kernel and drivers are for the real chip (\(chips)): the interrupt controller, GPU, display, storage and memory controllers of an iPhone, none of which this engine has."]
            if m.identities.contains(where: { $0.path("Ap,SecurePageTableMonitor") != nil || $0.path("Ap,RestoreSecurePageTableMonitor") != nil }) {
                why.append("Its page table monitor is built for that chip, and only the virtual iPhone's has been made to run.")
            }
            if m.identities.contains(where: { $0.path("SEP") != nil || $0.path("RestoreSEP") != nil }) {
                why.append("Its Secure Enclave firmware is encrypted with keys inside the real chip.")
            }
            reasons = why
        }
    }

    /// Reads an IPSW's manifest and nothing else: a megabyte or so, also from the web.
    public static func inspect(_ source: ByteSource) async throws -> (FirmwareReport, ZipArchive, BuildManifest) {
        let zip = try await ZipArchive(source)
        let manifest = try BuildManifest(try await zip.data("BuildManifest.plist", limit: 64 << 20))
        return (FirmwareReport(manifest), zip, manifest)
    }
}
