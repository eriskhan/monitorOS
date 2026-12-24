// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "MonitorOSCamera",
    platforms: [
        .macOS(.v13)
    ],
    products: [
        .executable(name: "monitoros-camera", targets: ["MonitorOSCamera"])
    ],
    targets: [
        .target(name: "MonitorOSCameraCore"),
        .executableTarget(
            name: "MonitorOSCamera",
            dependencies: ["MonitorOSCameraCore"],
            linkerSettings: [
                .linkedFramework("AppKit"),
                .linkedFramework("CoreImage"),
                .linkedFramework("CoreVideo"),
                .linkedFramework("Network")
            ]
        ),
        .testTarget(
            name: "MonitorOSCameraCoreTests",
            dependencies: ["MonitorOSCameraCore"]
        )
    ]
)
