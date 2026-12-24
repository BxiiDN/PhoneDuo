import Foundation

/// A firmware the app offers. Nothing of Apple's comes with the app: every file is fetched from Apple's own servers.
public struct Firmware: Identifiable, Hashable, Sendable {
    public enum Use: Hashable, Sendable {
        /// Its restore system starts on the virtual iPhone.
        case start
        /// A real iPhone's: it can be looked into, not started.
        case inspectOnly
    }
    public let id: String        // build
    public let name: String
    public let device: String
    public let url: URL
    public let bytes: Int64      // the whole image; starting takes 231 MB of it
    public let use: Use
    public let note: String

    public static let all: [Firmware] = [
        Firmware(id: "23B85", name: "iOS 26.1 restore system", device: "Virtual research iPhone (iPhone99,11, vresearch101)",
                 url: URL(string: "https://updates.cdn-apple.com/private-cloud-compute/399b664dd623358c3de118ffc114e42dcd51c9309e751d43bc949b98f4e31349")!,
                 bytes: 935_422_803, use: .start,
                 note: "Apple's firmware for its own virtual iPhone. The kernel, launchd and the restore service start; there is no Home Screen in it."),
        Firmware(id: "24C101", name: "iOS 27.3.1", device: "iPhone Duo (iPhone19,4)",
                 url: URL(string: "https://updates.cdn-apple.com/2026FallFCS/846e696e-ebd5-4bd7-8099-b33c9361b3a7/iPhone19,4_27.3.1_24C101_Restore.ipsw")!,
                 bytes: 14_257_948_877, use: .inspectOnly,
                 note: "The real iPhone Duo's firmware. It is built for the T8160 chip and cannot start here."),
    ]
}
