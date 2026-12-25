// swift-tools-version: 5.9
import PackageDescription
let package = Package(name: "DatagramTransport", products: [
    .library(name: "ArcsecDatagram", targets: ["ArcsecDatagram"])
], targets: [.target(name: "ArcsecDatagram", path: "Sources", publicHeadersPath: "include")], cxxLanguageStandard: .cxx20)
