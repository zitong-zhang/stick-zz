// zz 对讲：按住 K1 说话，屏幕显示状态和管家的回复。
// 这一步先做状态显示；回复的摘要和正文在下一步（Task 9）加
#include <M5Unified.h>

#include <string.h>

#include "app.h"
#include "../ui.h"

namespace {

std::string g_phase = "idle";   // idle / recording / transcribing / thinking，由 Mac 发来
bool g_zzOnline = true;         // 管家在不在。还没收到消息之前先当它在
bool g_linkUp = false;          // 蓝牙连没连上
bool g_held = false;            // 这次按下 K1 是认下的。松开时才发 ptt up
bool g_entered = false;         // 进入之后才画屏：切换过来时，名字要先显示 800 毫秒
std::string g_warn;             // 最近一条提示，例如“没听清”。显示 3 秒
uint32_t g_warnUntil = 0;
uint32_t g_phaseSince = 0;      // 进入当前状态的时刻。转写、思考超过一定时间没有新消息，就回到就绪

constexpr uint32_t kWaitMillis = 15000;   // 转写、思考这么久还没有新消息，就当 Mac 那头没有响应

const char* statusText() {
    if (!g_linkUp) return "未连接";
    if (!g_zzOnline) return "管家不在线";
    if (g_phase == "recording") return "录音中";
    if (g_phase == "transcribing") return "转写中";
    if (g_phase == "thinking") return "思考中";
    return "就绪";
}

uint16_t statusColor() {
    if (!g_linkUp) return TFT_DARKGREY;
    if (!g_zzOnline) return TFT_RED;
    if (g_phase == "recording") return TFT_RED;
    if (g_phase == "transcribing") return TFT_YELLOW;
    if (g_phase == "thinking") return TFT_BLUE;
    return TFT_GREEN;
}

void draw() {
    if (!g_entered) return;
    ui::clear(0, 0, ui::kWidth, ui::kHeight);
    ui::text("zz 对讲", 0, 0, TFT_WHITE);
    const char* status = statusText();
    ui::text(status, ui::kWidth - ui::textWidth(status) - 1, 0, statusColor());   // 状态靠右
    if (!g_warn.empty()) {
        ui::text(g_warn, 0, ui::kLineHeight * 2, TFT_YELLOW);
    } else if (g_phase == "idle") {
        ui::text("按住 KEY1 说话", 0, ui::kLineHeight * 2, TFT_DARKGREY);
    }
}

void enter() {
    g_entered = true;
    g_linkUp = ble_link::connected();
    g_warn.clear();
    draw();
}

void exit() {
    g_entered = false;
    if (g_held) {                  // 按着说话的时候被切走了：补一个松开，免得 Mac 那头一直录
        g_held = false;
        sendMessage("ptt", "up");
    }
    g_phase = "idle";
}

void tick(uint32_t now) {
    // 转写、思考要等 Mac 发来新的状态才会往前走。桥没在跑的话就会一直停在这里，所以加个超时
    if ((g_phase == "transcribing" || g_phase == "thinking") && now - g_phaseSince >= kWaitMillis) {
        g_phase = "idle";
        g_warn = "没有收到回应";
        g_warnUntil = now + 3000;
        draw();
    }
    if (!g_warn.empty() && now >= g_warnUntil) {
        g_warn.clear();
        draw();
    }
}

void key1(bool down) {
    if (down) {
        if (g_phase != "idle" || !g_linkUp || !g_zzOnline) return;   // 不是能说话的时候，按了不算
        g_held = true;
        g_phase = "recording";    // 本地先置成录音中，“录音中不能切换小程序”马上就生效，不用等 Mac 回话
        g_phaseSince = millis();
        g_warn.clear();
        draw();
        sendMessage("ptt", "down");
    } else {
        if (!g_held) return;
        g_held = false;
        g_phase = "transcribing";
        g_phaseSince = millis();
        draw();
        sendMessage("ptt", "up");
    }
}

bool busy() { return g_phase == "recording"; }

void message(JsonObject obj) {
    const char* type = obj["t"] | "";
    const char* value = obj["v"] | "";
    if (strcmp(type, "phase") == 0) {
        g_phase = value;
        g_phaseSince = millis();
        g_warn.clear();
    } else if (strcmp(type, "zz") == 0) {
        g_zzOnline = strcmp(value, "online") == 0;
    } else if (strcmp(type, "warn") == 0) {
        g_warn = obj["text"] | "";
        g_warnUntil = millis() + 3000;
    } else if (strcmp(type, "link") == 0) {         // 蓝牙连上、断开。这是主循环自己拼的内部消息
        g_linkUp = strcmp(value, "connected") == 0;
        if (!g_linkUp) {
            g_held = false;
            g_phase = "idle";
        }
    } else {
        return;
    }
    draw();
}

}  // namespace

App zzTalk = {"zz", "zz 对讲", enter, exit, tick, key1, busy, message};
