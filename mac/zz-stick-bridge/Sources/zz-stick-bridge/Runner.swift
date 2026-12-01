import Foundation
import ZZStickCore

/// `--run`：把设备和管家连起来的那部分。
/// 一轮对话怎么推进在 BridgeState 里（纯逻辑，有自测）。
/// 这里只管外围：替设备去跑 zz-voice、看着管家、把管家的回复送到设备上、定时保活
final class Runner {
    // 由 launchd 启动的时候 PATH 很短，所以一律写绝对路径
    static let voice = "/Users/yiyi/.local/bin/zz-voice"
    static let tmux = "/usr/local/bin/tmux"
    static let session = "zz"                  // 管家所在的 tmux 会话
    static let busyMark = "esc to interrupt"   // 管家忙着的时候，它画面最后一行上的字样
    static let keepAliveEvery: TimeInterval = 60
    /// 管家每轮回复结束时，zz-reply-sink（管家的 Stop hook）把摘要和正文写进这个文件
    static let replyFile = "/tmp/zz-last-reply.json"
    /// zz-voice 启动录音时，把录音进程的号写在这里
    static let voicePidFile = "/tmp/zz-voice.pid"
    /// 设备刚连上、或者重新连上的时候，屏幕上还没有回复。这么久以内的最近一条会重发一遍，不然重启一下设备就回看不了了
    static let replyResendWithin: TimeInterval = 30 * 60

    private let central: Central
    private var state = BridgeState()
    private var toldOnline: Bool?              // 上一次告诉设备的“管家在不在”
    private var lastBusy: Bool?
    private var lastKeepAlive = Date.distantPast
    private var timer: Timer?
    private var ticks: UInt64 = 0                 // 定时器每半秒跳一次；看管家、保活是隔一次做一回，也就是每秒一回
    private var lastReplyTs: Double?              // 已经读过、发过的最新一条回复的时间戳
    private var lastReply: Reply?                 // 最近读过的一条，留着设备重新连上时重发
    private let dateFormatter: DateFormatter = {
        let f = DateFormatter()
        f.locale = Locale(identifier: "en_US_POSIX")
        f.dateFormat = "yyyy-MM-dd"
        return f
    }()

    init(central: Central) {
        self.central = central
        central.onMessage = { [weak self] in self?.deviceSent($0) }
        central.onReady = { [weak self] in self?.deviceReady() }
        central.onLost = { [weak self] in self?.deviceLost() }
        central.exitWhenUnavailable = false          // 常驻服务：没有权限就等着，不要退出
        // 桥刚启动的时候，文件里可能还留着上一次的回复。那是以前的，不主动发；只记下来，设备连上时再发
        lastReply = readReply()
        lastReplyTs = lastReply?.ts
    }

    func start() {
        timer = Timer.scheduledTimer(withTimeInterval: 0.5, repeats: true) { [weak self] _ in self?.everyHalfSecond() }
    }

    private func everyHalfSecond() {
        ticks &+= 1
        if ticks % 2 == 1 { everySecond() }
        checkReplyFile()
    }

    // MARK: - 兜底：别让录音进程漏网

    /// 停录音之前先记下要喊停的是哪一个（perform），之后每秒看一眼它退出没有。过了宽限还在跑就是漏网的，停掉。
    /// zz-voice 在“按了一下马上就松开”时停不掉它（喊停来得太早），2026-12-01 有一个就这样录了十几分钟，麦克风一直开着。
    /// zz-voice 已经修了，这里是第二道保险。只管自己喊停过的那一个：别处（快捷键）启动的录音不归它管
    private func trackRecorder() {
        let now = Date().timeIntervalSinceReferenceDate
        if let pid = state.checkRecorder(now: now, alive: { kill($0, 0) == 0 }) {
            kill(pid, SIGTERM)
            log("⚠️ 桥喊停的录音进程 \(pid) 过了两秒还在跑，已经停掉。麦克风不会一直开着")
        }
    }

    /// zz-voice 启动录音时把录音进程的号写进文件，喊停之后就删了。所以要在喊停之前读
    private func recorderPidInFile() -> Int32? {
        guard let text = try? String(contentsOfFile: Self.voicePidFile, encoding: .utf8) else { return nil }
        return Int32(text.trimmingCharacters(in: .whitespacesAndNewlines))
    }

    // MARK: - 管家的回复

    private struct Reply {
        let ts: Double
        let summary: String
        let body: String
        var message: Message { .reply(summary: summary, body: body) }
    }

    private func readReply() -> Reply? {
        guard let data = try? Data(contentsOf: URL(fileURLWithPath: Self.replyFile)),
              let object = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any],
              let ts = object["ts"] as? Double else { return nil }
        return Reply(ts: ts, summary: object["summary"] as? String ?? "", body: object["body"] as? String ?? "")
    }

    /// zz-reply-sink 写文件是“先写旁边、再改名”，所以这里不会读到半个文件；读不到就是还没有
    private func checkReplyFile() {
        guard let reply = readReply(), reply.ts != lastReplyTs else { return }
        lastReplyTs = reply.ts
        lastReply = reply
        // 正文最多 600 字（zz-reply-sink 截的），整条消息两三千字节，设备那头一行最多收 4KB
        log("管家的回复：\(reply.summary)")
        central.send(encode(reply.message))
    }

    // MARK: - 设备那边

    private func deviceSent(_ message: Message) {
        switch message {
        case .ptt:
            let r = state.handle(message)
            perform(r.actions)
            tell(r.sends)
        default:
            break                                  // hello、app、pong：日志里已经有了
        }
    }

    /// 连上了，并且设备已经订阅好通知，这时候发过去的东西才送得到
    private func deviceReady() {
        toldOnline = nil                           // 设备那头什么都还不知道，重新告诉它
        lastBusy = nil
        lastKeepAlive = .distantPast
        tell(state.reset())
        // 最近的一条回复还算新的话再发一遍：设备重启过，或者断开又连上了，它屏幕上现在是空的
        if let last = lastReply, Date().timeIntervalSince1970 - last.ts < Self.replyResendWithin {
            central.send(encode(last.message))
        }
    }

    private func deviceLost() {
        perform(state.linkLost().actions)
    }

    private func tell(_ messages: [Message]) {
        for message in messages { central.send(encode(message)) }
    }

    // MARK: - 录音和转写

    private func perform(_ actions: [Action]) {
        for action in actions {
            switch action {
            case .startRecording:
                runCommand(path: Self.voice, arguments: ["start"])
            case .cancelRecording:
                noteRecorderToStop()
                runCommand(path: Self.voice, arguments: ["cancel"])
            case .stopRecording:
                noteRecorderToStop()
                // 转写要好几秒。放到后台去做，不然主线程被占着，蓝牙的回调、看着管家的定时器都得停
                let voice = Self.voice
                DispatchQueue.global(qos: .userInitiated).async {
                    let output = runCommand(path: voice, arguments: ["stop", "--json"]) ?? ""
                    DispatchQueue.main.async { [weak self] in self?.transcribed(output) }
                }
            }
        }
    }

    /// 要去喊停录音了，先把要喊停的那个进程记下来，宽限也从这一刻起算：
    /// 万一喊停的那条命令卡住不回来，到点照样能停掉它
    private func noteRecorderToStop() {
        state.stoppingRecorder(pid: recorderPidInFile(), now: Date().timeIntervalSinceReferenceDate)
    }

    private func transcribed(_ output: String) {
        let result = parseVoiceResult(output)
        switch result {
        case .success(let text): log("转写结果：\(text)")
        case .failure(let reason): log("没有转写出来（\(reason)）")
        case .unreadable: log("zz-voice 的输出看不懂：\(output.prefix(200))")
        }
        let told = state.transcriptionResult(ok: result.isSuccess, text: result.text, reason: result.reason,
                                             now: Date().timeIntervalSinceReferenceDate)
        tell(told)
    }

    // MARK: - 管家

    private func everySecond() {
        // 录音是 Mac 这头的事，设备没连上也要看着：漏网的录音进程不会因为设备断开就自己退出
        trackRecorder()
        // 设备还没连上，或者刚连上还没订阅好：这时候发过去的东西送不到，也没什么可看的，等下一秒
        guard central.isReady else { return }
        checkButler()
        // 定时发当天日期（电子木鱼靠它知道跨没跨天）和 ping。刚连上时 lastKeepAlive 是很久以前，所以会马上发一次
        guard Date().timeIntervalSince(lastKeepAlive) >= Self.keepAliveEvery else { return }
        lastKeepAlive = Date()
        central.send(encode(.time(dateFormatter.string(from: Date()))))
        central.send(encode(.ping))
    }

    /// 看一眼管家：在不在、忙不忙。变了才告诉设备
    private func checkButler() {
        // 会话不在的时候这条 tmux 命令会失败。所以跑一次就能同时知道在不在、忙不忙
        let pane = runCommand(path: Self.tmux, arguments: ["capture-pane", "-p", "-t", Self.session, "-S", "-6"])
        let online = pane != nil
        if online != toldOnline {
            toldOnline = online
            log("管家\(online ? "在线" : "不在线")")
            central.send(encode(.zzOnline(online)))
        }
        guard let pane else {
            lastBusy = nil
            return
        }
        let busy = pane.localizedCaseInsensitiveContains(Self.busyMark)
        if busy != lastBusy {
            lastBusy = busy
            log("管家现在\(busy ? "忙着" : "不忙")")
            central.send(encode(.busy(busy)))
        }
        tell(state.busy(busy, at: Date().timeIntervalSinceReferenceDate))
    }
}

// MARK: - 跑外面的命令、读 zz-voice 的结果

/// 同步跑一个命令，返回它的 stdout。跑不起来，或者退出码不是 0，就返回 nil
@discardableResult
private func runCommand(path: String, arguments: [String]) -> String? {
    let process = Process()
    process.executableURL = URL(fileURLWithPath: path)
    process.arguments = arguments
    let pipe = Pipe()
    process.standardOutput = pipe
    process.standardError = FileHandle.nullDevice       // zz-voice 自己把转写的报错记在 /tmp/zz-voice.err
    do {
        try process.run()
    } catch {
        log("跑不起来 \((path as NSString).lastPathComponent)：\(error.localizedDescription)")
        return nil
    }
    let data = pipe.fileHandleForReading.readDataToEndOfFile()   // 先读完再等它退出，输出多的话不会卡在管道上
    process.waitUntilExit()
    guard process.terminationStatus == 0 else { return nil }
    return String(data: data, encoding: .utf8)
}

private enum VoiceResult {
    case success(String)       // 听到的话
    case failure(String)       // short / empty / offline
    case unreadable

    var isSuccess: Bool { if case .success = self { return true }; return false }
    var text: String { if case .success(let text) = self { return text }; return "" }
    var reason: String { if case .failure(let reason) = self { return reason }; return "empty" }
}

/// 读 zz-voice stop --json 的输出。看不懂就当“没听清”，这样设备不会卡在转写中
private func parseVoiceResult(_ output: String) -> VoiceResult {
    let line = output.split(whereSeparator: \.isNewline).first.map(String.init) ?? ""
    guard let data = line.data(using: .utf8),
          let object = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any] else { return .unreadable }
    if object["ok"] as? Bool == true {
        return .success(object["text"] as? String ?? "")
    }
    return .failure(object["reason"] as? String ?? "empty")
}
