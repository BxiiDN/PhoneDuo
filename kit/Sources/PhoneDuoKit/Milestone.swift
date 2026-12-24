import Foundation

/// How far a run got, judged only by what the guest itself wrote: iBoot's strings on the USB port and the kernel's log.
public enum Milestone: Int, Codable, Comparable, CaseIterable, Sendable {
    case firstLoader, secondLoader, handedToKernel, kernel, launchd, restoreService

    public static func < (a: Milestone, b: Milestone) -> Bool { a.rawValue < b.rawValue }

    public var title: String {
        switch self {
        case .firstLoader: return "iBSS answered"
        case .secondLoader: return "iBEC answered"
        case .handedToKernel: return "Kernel handed over"
        case .kernel: return "iOS kernel running"
        case .launchd: return "launchd running"
        case .restoreService: return "Restore service running"
        }
    }

    /// The furthest thing a piece of the kernel's log shows, or nil if it shows none of them.
    public static func seen(in log: String) -> Milestone? {
        if log.contains("restored_external") { return .restoreService }
        if log.contains("launchd") || log.contains("xpcproxy") { return .launchd }
        // Any line the kernel stamps: "[   12.345678]: ..." or the one it starts with.
        if log.contains("Darwin Kernel Version") || log.range(of: #"\[ *[0-9]+\.[0-9]{6}\]: "#, options: .regularExpression) != nil { return .kernel }
        return nil
    }

    /// The kernel stopped itself: the first line of its panic text.
    public static func panic(in log: String) -> String? {
        guard let r = log.range(of: "panic(cpu ") else { return nil }
        return String(log[r.lowerBound...].prefix { $0 != "\n" }.prefix(300))
    }
}
