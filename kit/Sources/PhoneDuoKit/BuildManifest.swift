import Foundation

/// BuildManifest.plist: which devices an IPSW is for, and which files make up each kind of restore.
public struct BuildManifest {
    public struct Identity {
        public let raw: [String: Any]
        public var info: [String: Any] { raw["Info"] as? [String: Any] ?? [:] }
        public var deviceClass: String { info["DeviceClass"] as? String ?? "" }
        public var variant: String { info["Variant"] as? String ?? "" }
        public var erases: Bool { info["RestoreBehavior"] as? String == "Erase" }
        public var boardID: Int { Self.number(raw["ApBoardID"]) }
        public var chipID: Int { Self.number(raw["ApChipID"]) }
        public var securityDomain: Int { Self.number(raw["ApSecurityDomain"]) }
        public var components: [String: [String: Any]] { (raw["Manifest"] as? [String: [String: Any]]) ?? [:] }

        public func path(_ component: String) -> String? { (components[component]?["Info"] as? [String: Any])?["Path"] as? String }

        /// The manifest writes numbers as "0x8160" or as numbers.
        static func number(_ v: Any?) -> Int {
            if let n = v as? NSNumber { return n.intValue }
            guard let s = v as? String else { return -1 }
            return s.lowercased().hasPrefix("0x") ? Int(s.dropFirst(2), radix: 16) ?? -1 : Int(s) ?? -1
        }
    }

    public let version, build: String
    public let productTypes: [String]
    public let identities: [Identity]

    public init(_ data: Data) throws {
        guard let d = try? PropertyListSerialization.propertyList(from: data, options: [], format: nil) as? [String: Any],
              let list = d["BuildIdentities"] as? [[String: Any]] else { throw KitError("The IPSW's build manifest can't be read.") }
        version = d["ProductVersion"] as? String ?? ""
        build = d["ProductBuildVersion"] as? String ?? ""
        productTypes = d["SupportedProductTypes"] as? [String] ?? []
        identities = list.map(Identity.init(raw:))
    }

    /// The customer restore that erases, for a board. An IPSW can also hold a "Research" one, which is not that.
    public func eraseIdentity(board: Int, chip: Int) -> Identity? {
        identities.first { $0.boardID == board && $0.chipID == chip && $0.erases && !$0.variant.hasPrefix("Research") }
    }
}
