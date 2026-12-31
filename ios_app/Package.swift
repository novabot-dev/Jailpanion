// swift-tools-version: 6.2
import PackageDescription

let package = Package(
    name: "JailpanionCore",
    platforms: [
        .iOS(.v26),
        .macOS(.v13)
    ],
    products: [
        .library(name: "JailpanionCore", targets: ["JailpanionCore"])
    ],
    targets: [
        .target(name: "JailpanionCore", path: "Jailpanion/Core"),
        .testTarget(
            name: "JailpanionCoreTests",
            dependencies: ["JailpanionCore"],
            path: "JailpanionTests",
            resources: [
                .copy("../Fixtures")
            ]
        )
    ]
)
