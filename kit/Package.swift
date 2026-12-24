// swift-tools-version:5.9
// The parts of iPhone Duo that need no screen: reading firmware, asking Apple's signing server for a ticket, and
// taking a virtual iPhone from iBSS to its kernel. The app and the `phoneduo` command-line tool both use it.
import PackageDescription

let package = Package(
    name: "PhoneDuoKit",
    platforms: [.iOS(.v17), .macOS(.v13)],
    products: [.library(name: "PhoneDuoKit", targets: ["PhoneDuoKit"])],
    targets: [
        .systemLibrary(name: "CZlib"),
        .target(name: "PhoneDuoKit", dependencies: ["CZlib"]),
        .executableTarget(name: "phoneduo", dependencies: ["PhoneDuoKit"]),
        .testTarget(name: "PhoneDuoKitTests", dependencies: ["PhoneDuoKit"]),
    ]
)
