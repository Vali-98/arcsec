// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "ArcsecHost", platforms: [.macOS("15.0")], products: [.executable(name: "ArcsecHost", targets: ["ArcsecHost"])], targets: [
    .target(name: "VirtualDisplayBridge", publicHeadersPath: "include", cSettings: [.unsafeFlags(["-fobjc-arc"])], linkerSettings: [.linkedFramework("CoreGraphics"), .linkedFramework("Foundation")]),
    .executableTarget(name: "ArcsecHost", dependencies: ["VirtualDisplayBridge"])
])
