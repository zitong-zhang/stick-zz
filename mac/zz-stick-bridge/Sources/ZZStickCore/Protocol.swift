import Foundation

public enum Message: Equatable {
    case hello(fw: String), ptt(down: Bool), app(String), pong
    case phase(String), zzOnline(Bool), busy(Bool), heard(String), reply(summary: String, body: String)
    case warn(String), time(String), ping
    case unknown(String)
}

public struct LineFramer {
    var buf = Data()
    public init() {}
    public mutating func feed(_ data: Data) -> [String] {
        buf.append(data)
        var lines: [String] = []
        while let i = buf.firstIndex(of: 0x0A) {
            if i > buf.startIndex, let s = String(data: buf[buf.startIndex..<i], encoding: .utf8) { lines.append(s) }
            buf.removeSubrange(buf.startIndex...i)
        }
        if buf.count > 8192 { buf.removeAll() }
        return lines
    }
}

public func decode(_ line: String) -> Message {
    guard let d = line.data(using: .utf8),
          let obj = (try? JSONSerialization.jsonObject(with: d)) as? [String: Any],
          let t = obj["t"] as? String else { return .unknown(line) }
    switch t {
    // 设备到 Mac
    case "hello": return .hello(fw: obj["fw"] as? String ?? "")
    case "ptt": return .ptt(down: obj["v"] as? String == "down")
    case "app": return .app(obj["v"] as? String ?? "")
    case "pong": return .pong
    // Mac 到设备。Mac 这边本来只发不收，解码它们是为了自测时能检查发出去的格式对不对
    case "phase": return .phase(obj["v"] as? String ?? "")
    case "zz": return .zzOnline(obj["v"] as? String == "online")
    case "busy": return .busy(obj["v"] as? Bool ?? false)
    case "heard": return .heard(obj["text"] as? String ?? "")
    case "reply": return .reply(summary: obj["summary"] as? String ?? "", body: obj["body"] as? String ?? "")
    case "warn": return .warn(obj["text"] as? String ?? "")
    case "time": return .time(obj["date"] as? String ?? "")
    case "ping": return .ping
    default: return .unknown(t)
    }
}

public func encode(_ msg: Message) -> String {
    var obj: [String: Any] = [:]
    switch msg {
    case .phase(let v): obj = ["t": "phase", "v": v]
    case .zzOnline(let on): obj = ["t": "zz", "v": on ? "online" : "offline"]
    case .busy(let on): obj = ["t": "busy", "v": on]
    case .heard(let s): obj = ["t": "heard", "text": s]
    case .reply(let summary, let body): obj = ["t": "reply", "summary": summary, "body": body]
    case .warn(let s): obj = ["t": "warn", "text": s]
    case .time(let d): obj = ["t": "time", "date": d]
    case .ping: obj = ["t": "ping"]
    default: break                                   // 设备到 Mac 的那几种不归这里发
    }
    guard !obj.isEmpty,
          let data = try? JSONSerialization.data(withJSONObject: obj, options: [.sortedKeys]),
          let s = String(data: data, encoding: .utf8) else { return "" }
    return s
}

public func chunks(_ line: String, _ size: Int) -> [Data] {
    let d = Data((line + "\n").utf8)
    return stride(from: 0, to: d.count, by: size).map { d[$0..<min($0 + size, d.count)] }
}

public func runSelfTest() -> Bool {
    var ok = true
    func check(_ c: Bool, _ name: String) { if !c { ok = false; print("FAIL \(name)") } }
    var f = LineFramer()
    check(f.feed(Data("{\"t\":\"ptt\",\"v\":\"do".utf8)).isEmpty, "未成行不产出")
    let ls = f.feed(Data("wn\"}\n{\"t\":\"x\"}\n".utf8))
    check(ls == ["{\"t\":\"ptt\",\"v\":\"down\"}", "{\"t\":\"x\"}"], "跨包重组")
    check(decode(ls[0]) == .ptt(down: true), "解析 ptt")
    check(decode(encode(.heard("汇报项目"))) == .heard("汇报项目"), "中文往返")
    // 2026-11-30：原稿的 decode 不认 Mac 发出的那几种消息，上面这条"中文往返"其实是失败的。补全之后，每种都查一遍
    let sent: [Message] = [.phase("recording"), .zzOnline(false), .heard("汇报项目"), .reply(summary: "收到", body: "正文"),
                           .warn("没听清"), .time("2026-11-30"), .ping]
    for m in sent where decode(encode(m)) != m { check(false, "往返 \(m)") }
    check(decode("{\"t\":\"echo\",\"raw\":{\"t\":\"warn\"}}") == .unknown("echo"), "不认识的类型")
    check(decode(encode(.busy(true))) == .busy(true) && decode(encode(.busy(false))) == .busy(false), "busy 往返")
    check(decode("{\"t\":\"busy\",\"v\":true}") == .busy(true), "busy 的值是布尔量")

    // 桥的状态机（Task 10）
    var b = BridgeState()
    check(b.phase == "idle", "一开始是就绪")
    var r = b.handle(.ptt(down: true))
    check(r.actions == [.startRecording] && r.sends == [.phase("recording")], "就绪时按下：开始录音")
    check(b.handle(.ptt(down: true)).actions.isEmpty, "录音中又收到一次按下：不理")
    r = b.handle(.ptt(down: false))
    check(r.actions == [.stopRecording] && r.sends == [.phase("transcribing")], "录音中松开：停止录音去转写")
    check(b.handle(.ptt(down: false)).actions.isEmpty, "没在录音时收到松开：不理")
    check(b.handle(.ptt(down: true)).actions.isEmpty, "转写中按下：不理")
    var told = b.transcriptionResult(ok: false, text: "", reason: "short", now: 0)
    check(told == [.phase("idle"), .warn("太短了")], "转写失败（太短）：先回到就绪，再提示")
    check(b.handle(.ptt(down: true)).actions == [.startRecording], "回到就绪之后能再按")
    _ = b.handle(.ptt(down: false))
    told = b.transcriptionResult(ok: false, text: "", reason: "empty", now: 0)
    check(told == [.phase("idle"), .warn("没听清")], "没听清")
    _ = b.handle(.ptt(down: true))
    _ = b.handle(.ptt(down: false))
    told = b.transcriptionResult(ok: false, text: "", reason: "offline", now: 0)
    check(told == [.phase("idle"), .warn("管家不在线")], "管家不在线")
    _ = b.handle(.ptt(down: true))
    _ = b.handle(.ptt(down: false))
    told = b.transcriptionResult(ok: true, text: "汇报项目", now: 100)
    check(told == [.heard("汇报项目"), .phase("thinking")], "转写成功：把听到的话和“思考中”发给设备")
    check(b.busy(false, at: 100.5).isEmpty, "话刚发出去，管家还没开始忙：不能当成回完了")
    check(b.busy(true, at: 101.5).isEmpty, "管家开始忙了")
    check(b.busy(true, at: 102.5).isEmpty, "一直忙着：不动")
    check(b.busy(false, at: 103.5) == [.phase("idle")], "忙完了：回到就绪")
    check(b.busy(false, at: 200).isEmpty, "不在思考中的时候，忙不忙都不发消息")
    check(b.handle(.ptt(down: true)).actions == [.startRecording], "回完之后能再按")
    _ = b.handle(.ptt(down: false))
    _ = b.transcriptionResult(ok: true, text: "在吗", now: 300)
    check(b.busy(false, at: 303.9).isEmpty, "一直没见到忙：先等一等")
    check(b.busy(false, at: 304.1) == [.phase("idle")], "等够了还是没忙：也回到就绪，免得卡在思考中")
    check(b.reset() == [.phase("idle")], "就绪时设备重新连上：把当前状态告诉它")
    _ = b.handle(.ptt(down: true))
    var lost = b.linkLost()
    check(lost.actions == [.cancelRecording] && lost.sends.isEmpty && b.phase == "idle", "录音中蓝牙断了：取消录音，回到就绪。取消不等于 stop，不去转写，也没有消息可发")
    check(b.handle(.ptt(down: false)).actions.isEmpty, "断了之后的松开：不理")
    check(b.linkLost().actions.isEmpty, "不在录音时断开：什么都不用做")

    check(b.transcriptionResult(ok: false, text: "", reason: "silent", now: 0) == [.phase("idle"), .warn("没听到声音")], "录音里没出声")

    // 兜底：喊停之后录音进程迟迟不退出，就是漏网了
    var rec = BridgeState()
    check(rec.checkRecorder(now: 1100, alive: { _ in true }) == nil, "没喊过停：什么都不管")
    rec.stoppingRecorder(pid: 4242, now: 1000)
    check(rec.checkRecorder(now: 1001.9, alive: { _ in true }) == nil, "刚喊停：给它时间自己退出，宽限之内不算")
    check(rec.checkRecorder(now: 1002, alive: { _ in true }) == 4242, "宽限一过还在跑：漏网了，把它的号交出去")
    check(rec.checkRecorder(now: 1100, alive: { _ in true }) == nil, "只交一回：之后不再跟着它，它的号迟早会被别的进程用走")
    rec.stoppingRecorder(pid: 5, now: 1200)
    check(rec.checkRecorder(now: 1500, alive: { _ in false }) == nil, "它自己退出了：什么都不做")
    check(rec.checkRecorder(now: 1900, alive: { _ in true }) == nil, "  退出了之后也不再管")
    rec.stoppingRecorder(pid: nil, now: 1000)
    check(rec.checkRecorder(now: 1100, alive: { _ in true }) == nil, "没读到录音进程的号：没有可停的")
    var mid = BridgeState()
    _ = mid.handle(.ptt(down: true))
    mid.stoppingRecorder(pid: 9, now: 1000)
    _ = mid.handle(.ptt(down: false))
    _ = mid.transcriptionResult(ok: true, text: "在吗", now: 1001)
    _ = mid.handle(.ptt(down: true))
    check(mid.checkRecorder(now: 1003, alive: { _ in true }) == 9, "中间又开始了新的一轮：上一轮漏网的那个照样要停")

    _ = b.handle(.ptt(down: true))
    _ = b.handle(.ptt(down: false))
    lost = b.linkLost()
    check(lost.actions.isEmpty && b.phase == "transcribing", "转写中蓝牙断了：转写照常进行")
    check(b.reset() == [.phase("transcribing")], "转写中设备重新连上：告诉它在转写")
    told = b.transcriptionResult(ok: true, text: "在吗", now: 400)
    check(told.first == .some(.heard("在吗")), "设备回来之后，转写结果照常发给它")
    check(b.reset() == [.phase("thinking")], "思考中设备重新连上：告诉它在思考")
    check(chunks(encode(.ping), 5).count == 3, "分片")
    print(ok ? "自测全部通过" : "自测有失败")
    return ok
}
