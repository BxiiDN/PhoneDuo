import XCTest
@testable import PhoneDuoKit

final class StoreTests: XCTestCase {
    var root = URL(fileURLWithPath: "/")
    override func setUpWithError() throws {
        root = FileManager.default.temporaryDirectory.appendingPathComponent("phoneduo-\(UUID().uuidString)")
    }
    override func tearDown() { try? FileManager.default.removeItem(at: root) }

    func testPhonesAreKept() throws {
        let store = PhoneStore(root: root)
        XCTAssertEqual(store.all(), [])
        let a = VirtualPhone(name: "First", firmware: "23B85", diskGB: 16, created: Date(timeIntervalSince1970: 1))
        var b = VirtualPhone(name: "Second", firmware: "23B85", memoryMB: 999, cpus: 77, created: Date(timeIntervalSince1970: 2))
        XCTAssertEqual([b.memoryMB, b.cpus], [2048, 1], "what the engine doesn't offer isn't kept")
        XCTAssertNotEqual(a.ecid, b.ecid)
        try store.create(a)
        try store.create(b)
        XCTAssertThrowsError(try store.create(a))
        b.name = "Renamed"
        b.furthest = .launchd
        try store.save(b)
        try FileManager.default.createDirectory(at: root.appendingPathComponent("something else"), withIntermediateDirectories: true)
        XCTAssertEqual(store.all(), [a, b])
        try store.delete(a)
        XCTAssertEqual(store.all().map(\.name), ["Renamed"])
    }

    func testDiskIsSparseGrowsAndErases() throws {
        let store = PhoneStore(root: root), phone = VirtualPhone(name: "Disk", firmware: "23B85", diskGB: 16)
        try store.create(phone)
        func size(_ u: URL) throws -> UInt64 { try XCTUnwrap(FileManager.default.attributesOfItem(atPath: u.path)[.size] as? NSNumber).uint64Value }
        XCTAssertEqual(try size(store.disk(phone)), 16 << 30)
        XCTAssertEqual(try size(store.aux(phone)), 33_570_816)
        XCTAssertLessThan(store.usedBytes(phone), 1 << 20)
        let h = try FileHandle(forWritingTo: store.disk(phone))
        try h.write(contentsOf: Data(repeating: 7, count: 3 << 20))
        try h.close()
        XCTAssertGreaterThan(store.usedBytes(phone), 3 << 20)
        let grown = try store.grow(phone, toGB: 32)
        XCTAssertEqual(try size(store.disk(phone)), 32 << 30)
        XCTAssertEqual(store.all(), [grown])
        XCTAssertThrowsError(try store.grow(grown, toGB: 16))
        try store.erase(grown)
        XCTAssertLessThan(store.usedBytes(grown), 1 << 20)
        XCTAssertEqual(store.all().first?.ecid, phone.ecid, "erasing keeps the identity")
    }

    // MARK: Firmware

    static func identity(board: Int, chip: Int, device: String, paths: [String: String]) -> [String: Any] {
        ["ApBoardID": String(format: "0x%02X", board), "ApChipID": String(format: "0x%04X", chip), "ApSecurityDomain": "0x01",
         "Info": ["DeviceClass": device, "RestoreBehavior": "Erase", "Variant": "Darwin Cloud Customer Erase Install (IPSW)"],
         "Manifest": paths.mapValues { ["Info": ["Path": $0]] }]
    }
    static func image(build: String, products: [String], identities: [[String: Any]], files: [(String, Data, Bool)]) throws -> Data {
        let m: [String: Any] = ["ProductVersion": "26.1", "ProductBuildVersion": build, "SupportedProductTypes": products, "BuildIdentities": identities]
        return KitTests.zip([("BuildManifest.plist", try PropertyListSerialization.data(fromPropertyList: m, format: .xml, options: 0), true)] + files)
    }
    static let names = ["iBSS", "iBEC"] + BootFiles.payloads.map(\.component)

    func testFirmwareIsInstalledListedAndRemoved() async throws {
        let store = FirmwareStore(root: root)
        let paths = Dictionary(uniqueKeysWithValues: Self.names.map { ($0, "Firmware/\($0).im4p") })
        let files = paths.values.sorted().map { ($0, Data($0.utf8), true) }
        let phone = try Self.image(build: "23B85", products: ["iPhone99,11"], identities: [Self.identity(board: 0x90, chip: 0xfe01, device: "vresearch101ap", paths: paths)], files: files)
        let done = try await store.install(KitTests.MemorySource(data: phone)) { _, _ in }
        XCTAssertTrue(done.ready)
        XCTAssertEqual(done.report.verdict, .startsRestoreSystem)
        let real = try Self.image(build: "24C101", products: ["iPhone19,4"], identities: [Self.identity(board: 0x0e, chip: 0x8160, device: "v68ap", paths: ["SEP": "x"])], files: [])
        let other = try await store.install(KitTests.MemorySource(data: real)) { _, _ in }
        XCTAssertFalse(other.ready)
        XCTAssertEqual(store.all().map(\.id), ["23B85", "24C101"])
        try FileManager.default.removeItem(at: BootFiles.file("iBEC", in: store.folder("23B85")))
        XCTAssertEqual(store.all().first?.ready, false, "a missing file is noticed")
        try store.remove("23B85")
        XCTAssertEqual(store.all().map(\.id), ["24C101"])
        XCTAssertThrowsError(try store.remove("../24C101"))
    }

    func testOtherDevicesAreRefused() async throws {
        let store = FirmwareStore(root: root)
        for product in ["iPad16,3", "Mac16,1"] {
            let image = try Self.image(build: "23B85", products: [product], identities: [Self.identity(board: 1, chip: 0x8132, device: "x", paths: [:])], files: [])
            do {
                _ = try await store.install(KitTests.MemorySource(data: image)) { _, _ in }
                XCTFail("\(product) was taken")
            } catch let e as KitError { XCTAssertTrue(e.text.contains("iPhone firmware only"), e.text) }
        }
        let odd = try Self.image(build: "../../x", products: ["iPhone19,4"], identities: [], files: [])
        do {
            _ = try await store.install(KitTests.MemorySource(data: odd)) { _, _ in }
            XCTFail("a path was taken for a build")
        } catch is KitError {}
        XCTAssertEqual(store.all(), [])
    }

    // MARK: Judging a run

    func testMilestonesComeFromTheGuestsWords() {
        XCTAssertNil(Milestone.seen(in: ""))
        XCTAssertNil(Milestone.seen(in: "Entering recovery mode, starting command prompt"))
        XCTAssertEqual(Milestone.seen(in: "[   47.587401]: ApplePSCI - PSCI version 1.0"), .kernel)
        XCTAssertEqual(Milestone.seen(in: "System Policy: launchd(1) allow process-exec* /usr/libexec/xpcproxy"), .launchd)
        XCTAssertEqual(Milestone.seen(in: "Got new configuration descriptor from \"restored_external\""), .restoreService)
        XCTAssertLessThan(Milestone.kernel, .launchd)
        XCTAssertNil(Milestone.panic(in: "all is well"))
        XCTAssertEqual(Milestone.panic(in: "x\npanic(cpu 0 caller 0x1): cpu 1 failed to boot\nmore"), "panic(cpu 0 caller 0x1): cpu 1 failed to boot")
    }

    func testStatusDocumentSaysTheSame() throws {
        XCTAssertEqual(Set(Feature.all.map(\.id)).count, Feature.all.count)
        let doc = URL(fileURLWithPath: #filePath).deletingLastPathComponent().appendingPathComponent("../../../docs/STATUS.md").standardized
        let rows = try String(contentsOf: doc, encoding: .utf8).split(separator: "\n").compactMap { line -> String? in
            let cells = line.split(separator: "|").map { $0.trimmingCharacters(in: .whitespaces) }
            guard cells.count >= 3, cells[0].hasPrefix("`"), cells[0].hasSuffix("`") else { return nil }
            return cells[0].dropFirst().dropLast() + " " + cells[2]
        }
        XCTAssertEqual(rows.sorted(), Feature.all.map { "\($0.id) \($0.status.rawValue)" }.sorted())
    }

    func testHostPhones() {
        let gb: UInt64 = 1 << 30
        XCTAssertEqual([HostPhone(identifier: "iPhone14,5", memoryBytes: 4 * gb).name, HostPhone(identifier: "iPhone19,2", memoryBytes: 12 * gb).name], ["iPhone 13", "iPhone 18 Pro"])
        XCTAssertEqual(HostPhone(identifier: "iPhone14,5", memoryBytes: 4 * gb).suggestedMemoryMB, 1536)
        XCTAssertEqual(HostPhone(identifier: "iPhone14,2", memoryBytes: 6 * gb).suggestedMemoryMB, 2048)
        // Every iPhone from 13 to 18 is meant, and so is one that doesn't exist yet.
        for id in HostPhone.names.keys where !id.hasPrefix("iPhone13,") { XCTAssertTrue(HostPhone(identifier: id, memoryBytes: 8 * gb).isTarget, id) }
        let next = HostPhone(identifier: "iPhone20,1", memoryBytes: 12 * gb)
        XCTAssertTrue(next.isTarget && !next.tooOld && next.name == "iPhone20,1")
        // iPhone 12 has the instructions; iPhone 11 doesn't.
        XCTAssertFalse(HostPhone(identifier: "iPhone13,2", memoryBytes: 4 * gb).tooOld)
        XCTAssertTrue(HostPhone(identifier: "iPhone12,1", memoryBytes: 4 * gb).tooOld)
        XCTAssertFalse(HostPhone(identifier: "arm64", memoryBytes: 8 * gb).tooOld, "the simulator")
        XCTAssertEqual(VirtualPhone.memoryChoices.map(VirtualPhone.memoryText), ["1.5 GB", "2 GB", "3 GB", "4 GB"])
    }
}
