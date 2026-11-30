// swift-tools-version:5.9
import PackageDescription
let package = Package(
    name: "zz-stick-bridge",
    platforms: [.macOS(.v12)],           // 桥只在这台 Mac 上跑（macOS 15）；不声明的话会按很老的系统算，新的 API 用不了
    targets: [
        .target(name: "ZZStickCore"),
        .executableTarget(name: "zz-stick-bridge", dependencies: ["ZZStickCore"]),
    ]
)
