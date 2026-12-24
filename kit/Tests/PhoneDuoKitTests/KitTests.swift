import CZlib
import XCTest
@testable import PhoneDuoKit

/// Everything here is made up: no Apple file is needed or included.
final class KitTests: XCTestCase {
    // MARK: Making test files

    struct MemorySource: ByteSource {
        let data: Data
        func size() async throws -> UInt64 { UInt64(data.count) }
        func read(_ offset: UInt64, _ count: Int) async throws -> Data {
            guard let d = data.part(Int(offset), count) else { throw KitError("past the end") }
            return d
        }
    }

    static func le(_ v: UInt64, _ n: Int) -> Data { Data((0..<n).map { UInt8(v >> (8 * UInt64($0)) & 255) }) }
    static func crc(_ d: Data) -> UInt64 { UInt64(d.withUnsafeBytes { crc32(0, $0.bindMemory(to: UInt8.self).baseAddress, uInt(d.count)) }) }

    static func deflated(_ d: Data) -> Data {
        var z = z_stream(), input = [UInt8](d), out = [UInt8](repeating: 0, count: d.count + 1024)
        deflateInit2_(&z, 9, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY, ZLIB_VERSION, Int32(MemoryLayout<z_stream>.size))
        let n = input.withUnsafeMutableBufferPointer { i in
            out.withUnsafeMutableBufferPointer { o -> Int in
                z.next_in = i.baseAddress; z.avail_in = uInt(i.count); z.next_out = o.baseAddress; z.avail_out = uInt(o.count)
                XCTAssertEqual(deflate(&z, Z_FINISH), Z_STREAM_END)
                return o.count - Int(z.avail_out)
            }
        }
        deflateEnd(&z)
        return Data(out[0..<n])
    }

    /// Little-endian fields: (value, bytes).
    static func fields(_ parts: (UInt64, Int)...) -> Data { parts.reduce(into: Data()) { $0.append(le($1.0, $1.1)) } }

    /// A ZIP as Apple's are: 64-bit sizes and offsets in the extra field, and the 64-bit end record.
    static func zip(_ files: [(String, Data, Bool)], wide: Bool = true, badCRC: Bool = false) -> Data {
        var body = Data(), directory = Data()
        let big: UInt64 = 0xffff_ffff, n = UInt64(files.count)
        for (name, data, pack) in files {
            let stored = pack ? deflated(data) : data, at = UInt64(body.count), sum: UInt64 = badCRC ? 1 : crc(data)
            let method: UInt64 = pack ? 8 : 0, nameLength = UInt64(name.utf8.count), size = UInt64(data.count), packed = UInt64(stored.count)
            body.append(fields((0x0403_4b50, 4), (20, 2), (0, 2), (method, 2), (0, 4), (sum, 4), (0, 8), (nameLength, 2), (4, 2)))
            body.append(Data(name.utf8))
            body.append(le(0, 4))
            body.append(stored)
            let extra = wide ? fields((1, 2), (24, 2), (size, 8), (packed, 8), (at, 8)) : Data()
            directory.append(fields((0x0201_4b50, 4), (20, 2), (20, 2), (0, 2), (method, 2), (0, 4), (sum, 4), (wide ? big : packed, 4), (wide ? big : size, 4)))
            directory.append(fields((nameLength, 2), (UInt64(extra.count), 2), (0, 8), (0, 2), (wide ? big : at, 4)))
            directory.append(Data(name.utf8))
            directory.append(extra)
        }
        let start = UInt64(body.count), length = UInt64(directory.count)
        body.append(directory)
        if wide {
            body.append(fields((0x0606_4b50, 4), (44, 8), (45, 2), (45, 2), (0, 8), (n, 8), (n, 8), (length, 8), (start, 8)))
            body.append(fields((0x0706_4b50, 4), (0, 4), (start + length, 8), (1, 4)))
            body.append(fields((0x0605_4b50, 4), (0, 4), (0xffff, 2), (0xffff, 2), (big, 4), (big, 4), (0, 2)))
        } else {
            body.append(fields((0x0605_4b50, 4), (0, 4), (n, 2), (n, 2), (length, 4), (start, 4), (0, 2)))
        }
        return body
    }

    static func im4p(_ type: String, _ data: Data) -> Data {
        let parts: [Data] = [Image4.der(0x16, Data("IM4P".utf8)), Image4.der(0x16, Data(type.utf8)), Image4.der(0x16, Data("test-1".utf8)), Image4.der(4, data)]
        return Image4.der(0x30, parts.reduce(Data(), +))
    }

    static let rules: [[String: Any]] = [
        ["Conditions": ["ApCurrentProductionMode": true, "ApRequiresImage4": true], "Actions": ["EPRO": true]],
        ["Conditions": ["ApCurrentProductionMode": true, "ApDemotionPolicyOverride": "Demote", "ApRequiresImage4": true], "Actions": ["EPRO": false]],
        ["Conditions": ["ApRawSecurityMode": false], "Actions": ["ESEC": false]],
        ["Conditions": ["ApRawSecurityMode": true], "Actions": ["ESEC": true, "Skipped": 255]],
    ]

    static func manifest(products: [String], board: String, chip: String, variant: String = "Darwin Cloud Customer Erase Install (IPSW)") -> Data {
        let names = ["iBSS", "iBEC"] + BootFiles.payloads.map(\.component)
        var parts: [String: Any] = [:]
        for n in names { parts[n] = ["Digest": Data(n.utf8), "Trusted": true, "Info": ["Path": "Firmware/\(n).im4p", "RestoreRequestRules": rules]] as [String: Any] }
        parts["Unsigned"] = ["Info": ["Path": "x"]]
        func identity(_ variant: String) -> [String: Any] {
            ["ApBoardID": board, "ApChipID": chip, "ApSecurityDomain": "0x01", "UniqueBuildID": Data([1, 2]), "NeRDEpoch": 0, "Manifest": parts,
             "Info": ["DeviceClass": "test101ap", "Variant": variant, "RestoreBehavior": "Erase", "RequiresUIDMode": true] as [String: Any]]
        }
        let d: [String: Any] = ["ProductVersion": "26.1", "ProductBuildVersion": "23B85", "SupportedProductTypes": products,
                                "BuildIdentities": [identity("Research " + variant), identity(variant)]]
        return try! PropertyListSerialization.data(fromPropertyList: d, format: .xml, options: 0)
    }
    static var virtualPhone: Data { manifest(products: ["iPhone99,11"], board: "0x90", chip: "0xFE01") }

    // MARK: ZIP

    func testReadsBothKindsOfZip() async throws {
        let text = Data(String(repeating: "iBoot ", count: 400_000).utf8), small = Data([1, 2, 3])
        for wide in [true, false] {
            let z = try await ZipArchive(MemorySource(data: Self.zip([("a/b", text, true), ("c", small, false), ("empty", Data(), false)], wide: wide)))
            XCTAssertEqual(z.entries.count, 3)
            let a = try await z.data("a/b"), c = try await z.data("c"), e = try await z.data("empty")
            XCTAssertEqual(a, text)
            XCTAssertEqual(c, small)
            XCTAssertEqual(e, Data())
        }
    }

    func testRefusesDamagedZips() async throws {
        let good = Self.zip([("a", Data(repeating: 7, count: 5000), true)])
        await XCTAssertThrows { _ = try await ZipArchive(MemorySource(data: Data(repeating: 0, count: 4000))) }
        await XCTAssertThrows { _ = try await ZipArchive(MemorySource(data: Data(good.dropFirst(10)))) }
        let wrong = try await ZipArchive(MemorySource(data: Self.zip([("a", Data([1, 2, 3]), false)], badCRC: true)))
        await XCTAssertThrows { _ = try await wrong.data("a") }
        let z = try await ZipArchive(MemorySource(data: good))
        await XCTAssertThrows { _ = try await z.data("missing") }
        await XCTAssertThrows { _ = try await z.data("a", limit: 100) }
        // No byte of the directory may crash the reader, whatever it is changed to.
        let start = good.count - 22 - 20 - 56 - 80
        for at in start..<good.count {
            var d = good
            d[at] ^= 0xff
            if let z = try? await ZipArchive(MemorySource(data: d)) { for n in z.entries.keys { _ = try? await z.data(n, limit: 1 << 20) } }
        }
    }

    // MARK: Image4

    func testImage4() throws {
        let body = Data((0..<1000).map { UInt8($0 & 255) }), raw = Self.im4p("krnl", body), p = try Image4.payload(raw)
        XCTAssertEqual(p.type, "krnl")
        XCTAssertEqual(p.version, "test-1")
        XCTAssertFalse(p.encrypted)
        XCTAssertEqual(try Image4.contents(p), body)
        let ticket = Image4.der(0x30, Data([5, 0])), signed = try Image4.personalized(raw, ticket: ticket, as: "rkrn")
        let root = try XCTUnwrap(Image4.node(signed, 0, limit: signed.count)), c = try Image4.children(signed, of: root)
        XCTAssertEqual(c.map(\.tag), [0x16, 0x30, 0xa0])
        XCTAssertEqual(try Image4.payload(signed.part(c[1].start, c[1].end - c[1].start)!).type, "rkrn")
        XCTAssertEqual(signed.part(c[2].body, c[2].end - c[2].body), ticket)
        XCTAssertThrowsError(try Image4.personalized(raw, ticket: ticket, as: "toolong"))
    }

    func testEncryptedAndDamagedImage4() throws {
        let parts: [Data] = [Image4.der(0x16, Data("IM4P".utf8)), Image4.der(0x16, Data("sepi".utf8)), Image4.der(0x16, Data()), Image4.der(4, Data([9])), Image4.der(4, Data([1]))]
        let sealed = Image4.der(0x30, parts.reduce(Data(), +))
        let p = try Image4.payload(sealed)
        XCTAssertTrue(p.encrypted)
        XCTAssertThrowsError(try Image4.contents(p))
        let raw = Self.im4p("ibss", Data(count: 300))
        for n in 0..<raw.count { XCTAssertThrowsError(try Image4.payload(raw.prefix(n))) }
    }

    // MARK: What an IPSW is

    func verdict(_ products: [String], _ board: String, _ chip: String) throws -> FirmwareReport.Verdict {
        FirmwareReport(try BuildManifest(Self.manifest(products: products, board: board, chip: chip))).verdict
    }

    func testVerdicts() throws {
        XCTAssertEqual(try verdict(["iPhone99,11"], "0x90", "0xFE01"), .startsRestoreSystem)
        XCTAssertEqual(try verdict(["iPhone99,11"], "0x91", "0xFE01"), .notSigned)
        XCTAssertEqual(try verdict(["iPhone19,4"], "0x0E", "0x8160"), .realHardware)
        XCTAssertEqual(try verdict(["iPad16,3"], "0x08", "0x8132"), .notIPhone)
        XCTAssertEqual(try verdict(["VirtualMac2,1"], "0x20", "0xFE00"), .notIPhone)
        XCTAssertThrowsError(try BuildManifest(Data("no".utf8)))
    }

    func testBootFilesTakeTheCustomerRestore() throws {
        let files = try BootFiles(BuildManifest(Self.virtualPhone))
        XCTAssertFalse(files.identity.variant.hasPrefix("Research"))
        XCTAssertEqual(files.paths.count, 9)
        XCTAssertThrowsError(try BootFiles(BuildManifest(Self.manifest(products: ["iPhone19,4"], board: "0x0E", chip: "0x8160"))))
    }

    // MARK: The ticket

    func testTicketRequest() throws {
        let id = try BootFiles(BuildManifest(Self.virtualPhone)).identity
        let q = Ticket.request(id, ecid: 0x1234, nonce: Data([1]), sepNonce: Data([2]))
        XCTAssertEqual((q["ApECID"] as? NSNumber)?.uint64Value, 0x1234)
        XCTAssertEqual(q["ApBoardID"] as? Int, 0x90)
        XCTAssertEqual(q["ApChipID"] as? Int, 0xfe01)
        XCTAssertEqual(q["UID_MODE"] as? Bool, false)
        XCTAssertNotNil(q["PermitNeRDPivot"])
        XCTAssertNil(q["Unsigned"])
        let kernel = try XCTUnwrap(q["RestoreKernelCache"] as? [String: Any])
        XCTAssertEqual(kernel["EPRO"] as? Bool, true)
        XCTAssertEqual(kernel["ESEC"] as? Bool, true)
        XCTAssertNil(kernel["Skipped"])
        XCTAssertNil(kernel["Info"])
        XCTAssertNoThrow(try PropertyListSerialization.data(fromPropertyList: q, format: .xml, options: 0))
    }

    func testTicketAnswers() throws {
        let body = try PropertyListSerialization.data(fromPropertyList: ["ApImg4Ticket": Data([1, 2, 3])], format: .xml, options: 0)
        XCTAssertEqual(try Ticket.parse(Data("STATUS=0&MESSAGE=SUCCESS&REQUEST_STRING=".utf8) + body), Data([1, 2, 3]))
        XCTAssertThrowsError(try Ticket.parse(Data("STATUS=94&MESSAGE=This device isn't eligible for the requested build.".utf8))) {
            XCTAssertTrue($0.localizedDescription.contains("94"))
        }
        XCTAssertThrowsError(try Ticket.parse(Data()))
    }

    func testNonces() throws {
        let (ap, sep) = try XCTUnwrap(BootChain.nonces("CPID:FE01 NONC:0A1B SNON:FF"))
        XCTAssertEqual(ap, Data([0x0a, 0x1b]))
        XCTAssertEqual(sep, Data([0xff]))
        XCTAssertNil(BootChain.nonces("CPID:FE01 ECID:1"))
        XCTAssertNil(BootChain.nonces("NONC:ABC SNON:FF"))
    }

    // MARK: iBSS to the kernel, against an iBoot made of a list

    final class FakeBoot: RestorePort {
        var commands: [String] = [], received: [String] = [], buffer = Data(), stage = 0, refuse: String?
        func waitOnline() -> Bool { true }
        func reset() {}
        func write(type: UInt8, request: UInt8, value: UInt16, index: UInt16, _ data: Data) -> Int {
            if type == 0x41 { buffer = Data() }
            if type == 0x40 {
                let text = String(decoding: data.dropLast(), as: UTF8.self)
                commands.append("\(text)/\(request)")
                if text == refuse { return -2 }
                if let root = Image4.node(buffer, 0, limit: buffer.count), let c = try? Image4.children(buffer, of: root), c.count == 3,
                   let p = try? Image4.payload(buffer.part(c[1].start, c[1].end - c[1].start)!), !text.hasPrefix("setenv") {
                    received.append(p.type + ":" + String(decoding: buffer.part(c[2].body, c[2].end - c[2].body)!, as: UTF8.self))
                }
                if text == "go" { stage = 1 }
            }
            return data.count
        }
        func read(type: UInt8, request: UInt8, value: UInt16, index: UInt16, _ length: Int) -> Data? {
            Data([0, 3]) + "NONC:0\(stage) SNON:1\(stage)".data(using: .utf16LittleEndian)!
        }
        func bulk(endpoint: UInt8, _ data: Data) -> Int { XCTAssertEqual(endpoint, 4); buffer += data; return data.count }
    }

    func folder() async throws -> (URL, BootFiles) {
        let manifest = Self.virtualPhone, files = try BootFiles(BuildManifest(manifest))
        var list = [("BuildManifest.plist", manifest, true)]
        for (component, path) in files.paths { list.append((path, Self.im4p("orig", Data(component.utf8) + Data(count: 40_000)), component != "RestoreRamDisk")) }
        let dir = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        addTeardownBlock { try? FileManager.default.removeItem(at: dir) }
        let zip = try await ZipArchive(MemorySource(data: Self.zip(list)))
        XCTAssertFalse(files.isComplete(in: dir))
        try await files.fetch(from: zip, to: dir) { done, total in XCTAssertLessThanOrEqual(done, total) }
        XCTAssertTrue(files.isComplete(in: dir))
        try await files.fetch(from: zip, to: dir) { _, _ in } // again: nothing left to do
        return (dir, files)
    }

    func testBootChain() async throws {
        let (dir, files) = try await folder(), boot = FakeBoot()
        var stages: [BootChain.Stage] = []
        try await BootChain(port: boot, files: files, folder: dir, ecid: 7, sign: { _, ecid, nonce, sep in
            XCTAssertEqual(ecid, 7)
            return Data("T\(nonce[0])\(sep[0])".utf8)
        }, report: { stages.append($0) }).run(bootArguments: "-v")
        // iBEC under its own name with iBSS's ticket; everything after under its restore name with iBEC's.
        XCTAssertEqual(boot.received, ["orig:T016", "rspt:T117", "rtrx:T117", "rtsc:T117", "rdsk:T117", "rdtr:T117", "rsep:T117", "rkrn:T117"])
        XCTAssertEqual(boot.commands, ["go/1", "firmware/0", "firmware/0", "firmware/0", "ramdisk/0", "devicetree/0", "rsepfirmware/0", "setenv boot-args -v/0", "bootx/1"])
        XCTAssertEqual(stages.last, .handedOver)
    }

    func testBootChainStopsWhenRefused() async throws {
        let (dir, files) = try await folder(), boot = FakeBoot()
        boot.refuse = "devicetree"
        await XCTAssertThrows { try await BootChain(port: boot, files: files, folder: dir, ecid: 7, sign: { _, _, _, _ in Data([1]) }, report: { XCTAssertNotEqual($0, .handedOver) }).run() }
        XCTAssertFalse(boot.commands.contains("bootx/1"))
    }

    func testCatalogIsForIPhonesOnly() {
        for f in Firmware.all {
            XCTAssertEqual(f.url.scheme, "https")
            XCTAssertEqual(f.url.host, "updates.cdn-apple.com")
            XCTAssertTrue(f.device.contains("iPhone"))
        }
    }
}

func XCTAssertThrows(_ body: () async throws -> Void, file: StaticString = #filePath, line: UInt = #line) async {
    do { try await body(); XCTFail("did not fail", file: file, line: line) } catch {}
}
