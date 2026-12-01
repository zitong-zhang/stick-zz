#pragma once
#include <ArduinoJson.h>
#include <string>
#include "../ble_link.h"

// 一个小程序。三个小程序编译在同一个固件里，主循环只把按键、消息、定时刷新交给当前这一个
struct App {
    const char* id;                      // "zz" "muyu" "sand"
    const char* name;                    // 切换时在屏幕上显示的名字
    void (*onEnter)();                   // 切到它的时候调用，在这里画出自己的界面
    void (*onExit)();                    // 从它切走的时候调用。可以为空
    void (*onLoop)(uint32_t now_ms);
    void (*onKey1)(bool down);
    bool (*isBusy)();                    // 返回 true 的时候 K2 不切换小程序，比如 zz 对讲正在录音。可以为空
    void (*onMessage)(JsonObject obj);   // 只有当前小程序收到
};

extern App zzTalk;
extern App muyuApp;
extern App sandApp;
extern App* const kApps[];               // 按 K2 切换的顺序排
extern const int kAppCount;

// Mac 最近一次告诉的日期，形如 2026-12-01。桥每分钟发一次 time，主循环记在这里；还没收到过是空的。
// 消息只交给当前的小程序，电子木鱼要知道日期，可它不一定正在前台，所以由主循环统一记
extern std::string g_today;

// 发一条 {"t":类型} 或者 {"t":类型,"v":值} 给 Mac
inline void sendMessage(const char* type, const char* value = nullptr) {
    JsonDocument doc;
    doc["t"] = type;
    if (value) doc["v"] = value;
    std::string out;
    serializeJson(doc, out);
    Serial.printf("send %s\n", out.c_str());
    ble_link::sendLine(out);
}
