import Foundation

/// 桥要替设备去做的事
public enum Action: Equatable {
    case startRecording
    /// 停止录音、转写，结果通过 `transcriptionResult` 送回来
    case stopRecording
    /// 录音中途设备断开了。只是停下录音，不转写，也不发给管家
    case cancelRecording
}

/// zz 对讲这一轮进行到哪儿了。纯逻辑，不碰蓝牙、不碰录音，方便自测。
///
/// 设备发来 K1 的按下、松开，这里决定要不要录音；转写的结果送回来，这里决定告诉设备什么；
/// 每秒把管家的忙闲送进来，这里判断管家是不是回完了。
public struct BridgeState {
    /// 话发给管家之后，如果一直没见到它忙，最多等这么久就当它回完了（或者根本没反应）。
    /// 不设这个的话，回复特别快、轮询没赶上它忙的那一轮，设备就会一直停在“思考中”
    public static let waitBeforeGivingUp: TimeInterval = 4

    public private(set) var phase = "idle"      // idle / recording / transcribing / thinking
    private var seenBusy = false                // 这一轮里见没见过管家忙
    private var thinkingSince: TimeInterval = 0

    public init() {}

    /// 设备发来一条消息。返回要替它做的事，和要发给它的消息
    public mutating func handle(_ m: Message) -> (actions: [Action], sends: [Message]) {
        switch m {
        case .ptt(down: true):
            guard phase == "idle" else { return ([], []) }
            phase = "recording"
            return ([.startRecording], [.phase("recording")])
        case .ptt(down: false):
            guard phase == "recording" else { return ([], []) }
            phase = "transcribing"
            return ([.stopRecording], [.phase("transcribing")])
        default:
            return ([], [])
        }
    }

    /// 转写出来了。ok 的时候 text 是听到的话；不 ok 的时候 reason 是 short / empty / offline 之一
    public mutating func transcriptionResult(ok: Bool, text: String, reason: String = "", now: TimeInterval) -> [Message] {
        if ok {
            phase = "thinking"
            seenBusy = false
            thinkingSince = now
            return [.heard(text), .phase("thinking")]
        }
        phase = "idle"
        let what: String
        switch reason {
        case "offline": what = "管家不在线"
        case "short": what = "太短了"
        case "silent": what = "没听到声音"          // 录音里没出声，没去转写
        default: what = "没听清"                     // empty：转写了，但是没听出话来
        }
        // 先告诉设备回到了就绪，再发提示。反过来的话，设备一变回就绪就把刚收到的提示当成旧的收掉了
        // （2026-12-01 整机测试的时候，“太短了”就是这样在屏幕上一闪而过的）
        return [.phase("idle"), .warn(what)]
    }

    /// 每秒把管家的忙闲送进来。管家回完了就回到就绪，并返回要发给设备的消息
    public mutating func busy(_ busy: Bool, at now: TimeInterval) -> [Message] {
        guard phase == "thinking" else { return [] }
        if busy {
            seenBusy = true
            return []
        }
        // 不忙：见过它忙，现在就是回完了。一直没见它忙的话，话可能还没被处理，等一等再判断
        guard seenBusy || now - thinkingSince >= Self.waitBeforeGivingUp else { return [] }
        phase = "idle"
        return [.phase("idle")]
    }

    /// 蓝牙断了。录音中的那一轮取消：设备发不来“松开”，录下去没有意义
    public mutating func linkLost() -> (actions: [Action], sends: [Message]) {
        guard phase == "recording" else { return ([], []) }
        phase = "idle"
        return ([.cancelRecording], [])
    }

    /// 设备（重新）连上了，把当前的状态告诉它
    public mutating func reset() -> [Message] {
        return [.phase(phase)]
    }

    // MARK: - 兜底：别让录音进程漏网

    /// 喊停录音之后，给它这么长的时间退出。过了还在跑的就是漏网的。
    /// zz-voice 停录音最多花一秒钟（喊三声，再硬来），两秒足够
    public static let recorderGrace: TimeInterval = 2
    /// 桥喊过停、还没确认退出的那个录音进程，和喊它的时刻
    private var stoppedRecorder: (pid: Int32, toldAt: TimeInterval)?

    /// 桥去喊停录音了。pid 是要去喊停的那个录音进程，没读到它的号就是 nil
    public mutating func stoppingRecorder(pid: Int32?, now: TimeInterval) {
        guard let pid else { stoppedRecorder = nil; return }
        stoppedRecorder = (pid: pid, toldAt: now)
    }

    /// 每秒问一回。alive 去问系统：那个录音进程现在还在不在。
    /// 返回它的号，就是它漏网了、该停掉；返回 nil 是不用管。
    /// 有了结论（它退出了，或者号交出去了）就不再跟着它：它的号迟早会被别的进程用走，不能一直拿它去停东西
    public mutating func checkRecorder(now: TimeInterval, alive: (Int32) -> Bool) -> Int32? {
        guard let r = stoppedRecorder else { return nil }
        guard alive(r.pid) else {                    // 它已经退出了
            stoppedRecorder = nil
            return nil
        }
        guard now - r.toldAt >= Self.recorderGrace else { return nil }
        stoppedRecorder = nil
        return r.pid
    }
}
