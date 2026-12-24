import Foundation

/// The iPhone the app itself runs on: which one it is, and whether the engine can run there.
public struct HostPhone: Equatable, Sendable {
    /// The hardware identifier, such as "iPhone14,5".
    public let identifier: String
    public let memoryBytes: UInt64

    public init(identifier: String, memoryBytes: UInt64) { (self.identifier, self.memoryBytes) = (identifier, memoryBytes) }

    /// What the number after "iPhone" says about age: 14 is the iPhone 13's. Nil for anything that isn't an iPhone.
    var generation: Int? {
        guard identifier.hasPrefix("iPhone") else { return nil }
        return Int(identifier.dropFirst(6).prefix { $0.isNumber })
    }

    /// The engine copies guest instructions that need Armv8.5, which starts with the A14 (iPhone 12). Without them the app
    /// would crash in the middle of a boot. A newer iPhone than this list knows has them too.
    public var tooOld: Bool { generation.map { $0 < 13 } ?? false }

    public var name: String { Self.names[identifier] ?? identifier }

    /// The iPhones this version is made for: iPhone 13 (A15) to iPhone 18, and later ones.
    public var isTarget: Bool { generation.map { $0 >= 14 } ?? false }

    /// What a new virtual iPhone gets: 2 GB, or less where the host has 4 GB in all, as the iPhone 13 and 13 mini do.
    public var suggestedMemoryMB: Int { memoryBytes < 5 << 30 ? VirtualPhone.memoryChoices[0] : 2048 }

    /// From Apple's identifiers as AppleDB lists them, December 2026.
    static let names: [String: String] = [
        "iPhone13,1": "iPhone 12 mini", "iPhone13,2": "iPhone 12", "iPhone13,3": "iPhone 12 Pro", "iPhone13,4": "iPhone 12 Pro Max",
        "iPhone14,2": "iPhone 13 Pro", "iPhone14,3": "iPhone 13 Pro Max", "iPhone14,4": "iPhone 13 mini", "iPhone14,5": "iPhone 13",
        "iPhone14,6": "iPhone SE (3rd generation)", "iPhone14,7": "iPhone 14", "iPhone14,8": "iPhone 14 Plus",
        "iPhone15,2": "iPhone 14 Pro", "iPhone15,3": "iPhone 14 Pro Max", "iPhone15,4": "iPhone 15", "iPhone15,5": "iPhone 15 Plus",
        "iPhone16,1": "iPhone 15 Pro", "iPhone16,2": "iPhone 15 Pro Max",
        "iPhone17,1": "iPhone 16 Pro", "iPhone17,2": "iPhone 16 Pro Max", "iPhone17,3": "iPhone 16", "iPhone17,4": "iPhone 16 Plus",
        "iPhone17,5": "iPhone 16e",
        "iPhone18,1": "iPhone 17 Pro", "iPhone18,2": "iPhone 17 Pro Max", "iPhone18,3": "iPhone 17", "iPhone18,4": "iPhone Air",
        "iPhone18,5": "iPhone 17e",
        "iPhone19,2": "iPhone 18 Pro", "iPhone19,3": "iPhone 18 Pro Max", "iPhone19,4": "iPhone Duo", "iPhone19,7": "iPhone 18 Pro Max",
    ]
}
