import Foundation

public enum Message: Equatable {
    case hello(fw: String), ptt(down: Bool), app(String), pong
    case phase(String), zzOnline(Bool), heard(String), reply(summary: String, body: String)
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
    case .heard(let s): obj = ["t": "heard", "text": s]
    case .reply(let summary, let body): obj = ["t": "reply", "summary": summary, "body": body]
    case .warn(let s): obj = ["t": "warn", "text": s]
    case .time(let d): obj = ["t": "time", "date": d]
    case .ping: obj = ["t": "ping"]
    default: break                                   // 设备到 Mac 的那几种不归这里发
    }
    guard !obj.isEmpty,
          let data = try? JSONSerialization.data(withJSONObject: obj),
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
    check(chunks(encode(.ping), 5).count == 3, "分片")
    print(ok ? "自测全部通过" : "自测有失败")
    return ok
}
