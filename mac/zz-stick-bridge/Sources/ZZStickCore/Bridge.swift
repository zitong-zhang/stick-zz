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
        let what = (reason == "offline") ? "管家不在线" : (reason == "short" ? "太短了" : "没听清")
        return [.warn(what), .phase("idle")]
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
}
