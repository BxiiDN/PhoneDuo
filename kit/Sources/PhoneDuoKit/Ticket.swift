import Foundation
#if canImport(FoundationNetworking)
import FoundationNetworking
#endif

/// Asks Apple's signing server for the ticket (ApTicket) that lets a machine start a firmware, as every restore does.
/// What goes out is the firmware's own digests and the virtual machine's made-up ECID and nonces: nothing about the
/// person or their iPhone. The field names and rules are those of the open-source libtatsu and idevicerestore.
public enum Ticket {
    static let server = URL(string: "https://gs.apple.com/TSS/controller?action=2")!

    /// The request, as a property list.
    public static func request(_ id: BuildManifest.Identity, ecid: UInt64, nonce: Data, sepNonce: Data, uuid: UUID = UUID()) -> [String: Any] {
        var q: [String: Any] = [
            "@HostPlatformInfo": "mac", "@VersionInfo": "libauthinstall-1104.0.9", "@UUID": uuid.uuidString, "@ApImg4Ticket": true,
            "ApECID": NSNumber(value: ecid), "ApNonce": nonce, "SepNonce": sepNonce, "ApProductionMode": true, "ApSecurityMode": true,
            "ApBoardID": id.boardID, "ApChipID": id.chipID, "ApSecurityDomain": id.securityDomain,
        ]
        for key in ["UniqueBuildID", "Ap,OSLongVersion", "Ap,OSReleaseType", "Ap,ProductMarketingVersion", "Ap,ProductType", "Ap,SDKPlatform",
                    "Ap,Target", "Ap,TargetType", "Ap,Timestamp", "NeRDEpoch", "PearlCertificationRootPub", "AllowNeRDBoot"] {
            if let v = id.raw[key] { q[key] = v }
        }
        if id.raw["NeRDEpoch"] != nil { q["PermitNeRDPivot"] = Data() }
        if id.info["RequiresUIDMode"] as? Bool == true {
            q["UID_MODE"] = false
            q["Ap,SikaFuse"] = 0
        }
        // Signed on their own, or not signed at all.
        let apart: Set<String> = ["BasebandFirmware", "SE,UpdatePayload", "BaseSystem", "Diags", "Ap,ExclaveOS"]
        for (name, component) in id.components where !apart.contains(name) {
            guard let info = component["Info"] as? [String: Any], info["IsFTAB"] as? Bool != true else { continue }
            let trusted = component["Trusted"] as? Bool == true, rules = info["RestoreRequestRules"] as? [[String: Any]]
            guard rules != nil || trusted else { continue }
            var entry = component
            entry["Info"] = nil
            if let rules { apply(rules, to: &entry) } else {
                entry["EPRO"] = true
                entry["ESEC"] = true
            }
            if trusted, entry["Digest"] == nil { entry["Digest"] = Data() }
            q[name] = entry
        }
        return q
    }

    /// A production machine in its normal security mode; a rule about anything else (demotion) does not hold.
    private static func apply(_ rules: [[String: Any]], to entry: inout [String: Any]) {
        let state = ["ApRawProductionMode", "ApCurrentProductionMode", "ApRawSecurityMode", "ApRequiresImage4"]
        for rule in rules {
            guard let conditions = rule["Conditions"] as? [String: Any], let actions = rule["Actions"] as? [String: Any],
                  conditions.allSatisfy({ state.contains($0.key) && $0.value as? Bool == true }) else { continue }
            for (key, value) in actions where (value as? NSNumber)?.intValue != 255 { entry[key] = value }
        }
    }

    /// Apple's answer: the ticket, or why not.
    static func parse(_ answer: Data) throws -> Data {
        let mark = Data("REQUEST_STRING=".utf8)
        if let r = answer.range(of: mark),
           let d = try? PropertyListSerialization.propertyList(from: answer.subdata(in: r.upperBound..<answer.endIndex), options: [], format: nil) as? [String: Any],
           let ticket = d["ApImg4Ticket"] as? Data { return ticket }
        let line = String(decoding: answer.prefix(300), as: UTF8.self)
        if line.contains("STATUS=94") { throw KitError("Apple doesn't sign this firmware for this kind of device (status 94).") }
        throw KitError("Apple's signing server gave no ticket: \(line.prefix(120))")
    }

    public static func fetch(_ id: BuildManifest.Identity, ecid: UInt64, nonce: Data, sepNonce: Data) async throws -> Data {
        // For tests on systems without Apple's root certificate; Apple serves both, and iBoot checks the ticket itself.
        let url = ProcessInfo.processInfo.environment["PHONEDUO_TSS"].flatMap(URL.init(string:)) ?? server
        var r = URLRequest(url: url)
        r.httpMethod = "POST"
        r.timeoutInterval = 30
        r.setValue("text/xml; charset=\"utf-8\"", forHTTPHeaderField: "Content-Type")
        r.setValue("InetURL/1.0", forHTTPHeaderField: "User-Agent")
        r.setValue("no-cache", forHTTPHeaderField: "Cache-Control")
        r.httpBody = try PropertyListSerialization.data(fromPropertyList: request(id, ecid: ecid, nonce: nonce, sepNonce: sepNonce), format: .xml, options: 0)
        return try parse(try await URLSession.shared.data(for: r).0)
    }
}
