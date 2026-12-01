import Foundation
import ZZStickCore

// MARK: - 入口
//
// --selftest   只测协议层和桥的状态机，不碰蓝牙
// --listen     连上设备，把它发来的消息打印出来
// --send       发一条或者几条消息，验证用
// --run        正式工作。逻辑在 Runner.swift，蓝牙连接在 BLE.swift

var arguments = Array(CommandLine.arguments.dropFirst())
if arguments.first == "--selftest" {
    exit(runSelfTest() ? 0 : 1)
}
guard ["--listen", "--send", "--run"].contains(arguments.first) else {
    print(arguments.isEmpty ? usage : "参数不对\n\n\(usage)")
    exit(2)
}

if arguments.first == "--run" {
    // 这两个要一直被拿着：蓝牙框架和定时器对它们的引用都是弱的，没人拿着就会被回收掉，之后什么都不响应
    let central = Central()
    let runner = Runner(central: central)
    runner.start()
    log("桥已启动，等设备…（Ctrl-C 结束）")
    RunLoop.main.run()
}

var toSend: [String] = []
var every: Double = 0                                  // 发多条的时候，每条之间隔多久再发下一条
var rest = Array(arguments.dropFirst())
if rest.first == "--every" {                           // 用来看屏幕上的状态变化：按顺序、按间隔发多条
    guard rest.count >= 2, let milliseconds = Double(rest[1]), milliseconds >= 0 else {
        print("--every 后面要跟一个毫秒数\n\n\(usage)")
        exit(2)
    }
    every = milliseconds / 1000
    rest.removeFirst(2)
}
if arguments.first == "--send" {
    toSend = rest
    if toSend.isEmpty {
        print("--send 后面要跟至少一条 JSON\n\n\(usage)")
        exit(2)
    }
}

let central = Central()
var sent = false
var ready = false
central.onReady = {
    ready = true
    guard !toSend.isEmpty, !sent else { return }       // 断开又连上的时候不重发
    sent = true
    // 这只是验证用的发法，没有做间隔之外的流控。桥正式收发消息是 Runner 的事
    for (offset, message) in toSend.enumerated() {
        DispatchQueue.main.asyncAfter(deadline: .now() + every * Double(offset)) { central.send(message) }
    }
    DispatchQueue.main.asyncAfter(deadline: .now() + every * Double(toSend.count - 1) + 10) { exit(0) }   // 发完再听 10 秒
}
if !toSend.isEmpty {                                   // 发送模式下，30 秒内设备没就绪就算失败
    DispatchQueue.main.asyncAfter(deadline: .now() + 30) {
        guard !ready else { return }
        log("30 秒内没连上设备")
        exit(1)
    }
}
log("等设备…（Ctrl-C 结束）")
RunLoop.main.run()
