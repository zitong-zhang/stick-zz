// zz 对讲：长按 K1 说话，短按 K1 让回复挪一行，屏幕显示状态、一句话摘要和管家的回复。
//
// K1 分两种（2026-12-01 按用户的要求改的，原来是“按住就录音、正文自动滚动”）：
//   短按   按下后不到半秒就松开。正文往下挪一行；已经在最后一屏就回到开头
//   长按   按住满半秒才开始录音，右上角变成红色的“录音中”，从这一刻起说的话才算数；松开后发送
// 这样短按绝不会误触发录音。代价是想说话要先按住半秒，看到“录音中”再开口
//
// 版面（横屏 240×135，12 像素的字，一行占 16 像素）：
//   第 1 行    左边“zz 对讲”，右边是状态。回复还有下文没显示到的时候，状态左边有一个向下的箭头
//   第 2 行    一句话摘要。有提示（“没听清”这类）的时候，这一行临时让给提示
//   第 3 到 8 行  正文
#include <M5Unified.h>

#include <string.h>
#include <string>
#include <vector>

#include "app.h"
#include "../core/press.h"
#include "../core/textscroll.h"
#include "../core/textwrap.h"
#include "../ui.h"

namespace {

std::string g_phase = "idle";   // idle / recording / transcribing / thinking，由 Mac 发来
bool g_zzOnline = true;         // 管家在不在。还没收到消息之前先当它在
bool g_zzBusy = false;         // 管家正在忙别的（电脑上正说着话）。这时候说话可以，但要排队
bool g_linkUp = false;          // 蓝牙能不能收发
bool g_held = false;            // 正在按住说话：已经开始录音了，松开时要发 ptt up
bool g_entered = false;         // 进入之后才画屏：切换过来时，名字要先显示 800 毫秒
std::string g_warn;             // 最近一条提示，例如“没听清”。显示 3 秒
uint32_t g_warnUntil = 0;
uint32_t g_lastFromMac = 0;     // 最后一次收到 Mac 发来的任何消息的时刻。转写、思考的时候这么久没收到，就当 Mac 那头没有响应
std::string g_summary;          // 一句话摘要
std::vector<std::string> g_lines;   // 正文折好的一行一行
textscroll::Scroller g_scroll;  // 正文区显示到哪儿了
textpress::Press g_key;         // K1 是短按还是长按

constexpr uint32_t kHoldMillis = 500;     // K1 按住这么久才算要说话
// 转写、思考的时候，这么久没有收到 Mac 发来的任何消息，就当那边没有响应，回到就绪。
// 这是给“蓝牙还连着、桥却卡死了”兜底的。桥的进程如果直接挂了，蓝牙连接会跟着断，那走的是另一条路，马上就恢复。
// 必须比桥的保活间隔（60 秒）长：管家处理一件长的事可能要好几分钟，这期间桥只在保活的时候发消息，
// 两条保活之间有 60 秒的空档。2026-12-01 端到端的时候，15 秒的窗口就在这个空档里误触发过一次，
// 把“管家还没回完”当成了“没有回应”
constexpr uint32_t kWaitMillis = 90000;
constexpr int kSummaryY = ui::kLineHeight * 1;                         // 第 2 行
constexpr int kBodyY = ui::kLineHeight * 2;                            // 第 3 行起
constexpr int kBodyRows = (ui::kHeight - kBodyY) / ui::kLineHeight;    // 正文有几行，是 6
constexpr int kBodyHeight = kBodyRows * ui::kLineHeight;

// 正文先画在这块内存画布上，画完再一次推到屏幕上。直接往屏幕上一边擦一边画的话会闪
lgfx::v1::LGFX_Sprite g_canvas;
bool g_canvasReady = false;

const char* statusText() {
    if (!g_linkUp) return "未连接";
    if (!g_zzOnline) return "管家不在线";
    if (g_phase == "recording") return "录音中";
    if (g_phase == "transcribing") return "转写中";
    if (g_phase == "thinking") return "思考中";
    if (g_zzBusy) return "管家忙";
    return "就绪";
}

uint16_t statusColor() {
    if (!g_linkUp) return TFT_DARKGREY;
    if (!g_zzOnline) return TFT_RED;
    if (g_phase == "recording") return TFT_RED;
    if (g_phase == "transcribing") return TFT_YELLOW;
    if (g_phase == "thinking") return TFT_BLUE;
    if (g_zzBusy) return TFT_YELLOW;
    return TFT_GREEN;
}

// 现在是不是能说话的时候：就绪、蓝牙能收发、管家在线
bool canTalk() { return g_linkUp && g_zzOnline && g_phase == "idle"; }

void ensureCanvas() {
    if (g_canvasReady) return;
    g_canvas.setColorDepth(16);
    g_canvas.createSprite(ui::kWidth, kBodyHeight);
    g_canvasReady = true;
}

void drawBody() {
    g_canvas.fillScreen(TFT_BLACK);
    if (g_lines.empty()) {
        if (g_phase == "idle" && g_warn.empty()) ui::text(g_canvas, "长按 KEY1 说话", 0, 0, TFT_DARKGREY);
    } else {
        for (size_t row = 0; row < kBodyRows && g_scroll.top + row < g_lines.size(); ++row) {
            ui::text(g_canvas, g_lines[g_scroll.top + row], 0, static_cast<int>(row) * ui::kLineHeight, TFT_WHITE);
        }
    }
    g_canvas.pushSprite(&M5.Display, 0, kBodyY);
}

void draw() {
    if (!g_entered) return;
    ui::clear(0, 0, ui::kWidth, kBodyY);   // 前两行。正文区由 drawBody 自己擦
    ui::text("zz 对讲", 0, 0, TFT_WHITE);
    const char* status = statusText();
    int status_x = ui::kWidth - ui::textWidth(status) - 1;   // 状态靠右
    ui::text(status, status_x, 0, statusColor());
    if (g_scroll.more(g_lines.size(), static_cast<size_t>(kBodyRows))) {   // 后面还有没显示到的：提示一下短按能往下看
        ui::text("↓", status_x - ui::kGlyphHeight - ui::kLineGap, 0, TFT_WHITE);
    }
    if (!g_warn.empty()) {
        ui::text(g_warn, 0, kSummaryY, TFT_YELLOW);
    } else if (!g_summary.empty()) {
        ui::text(textwrap::firstLine(g_summary, ui::kCols), 0, kSummaryY, TFT_CYAN);
    }
    drawBody();
}

// 换一段正文：折行，回到开头
void setBody(const std::string& text) {
    g_lines.clear();
    if (!text.empty()) g_lines = textwrap::wrap(textwrap::sanitize(text), ui::kCols);
    g_scroll.reset();
}

void enter() {
    ensureCanvas();
    g_entered = true;
    g_linkUp = ble_link::connected();
    g_lastFromMac = millis();
    g_warn.clear();
    draw();
}

void exit() {
    g_entered = false;
    g_key.release();              // 按着 K1 的时候被切走了：忘了这次按压
    if (g_held) {                 // 按住说话的时候被切走了：补一个松开，免得 Mac 那头一直录
        g_held = false;
        sendMessage("ptt", "up");
    }
    g_phase = "idle";
}

void tick(uint32_t now) {
    // K1 按住了足够久，并且现在是能说话的时候：开始录音。
    // 本地先置成录音中，“录音中不能切换小程序”马上就生效，不用等 Mac 回话
    if (g_key.tick(now, kHoldMillis) == textpress::Event::hold && canTalk()) {
        g_held = true;
        g_phase = "recording";
        g_lastFromMac = now;
        g_warn.clear();
        draw();
        sendMessage("ptt", "down");
    }
    // 转写、思考要等 Mac 发来新的状态才会往前走。桥没在跑的话就会一直停在这里，所以加个超时
    if ((g_phase == "transcribing" || g_phase == "thinking") && now - g_lastFromMac >= kWaitMillis) {
        Serial.println("no answer from Mac, back to idle");
        g_phase = "idle";
        g_warn = "没有收到回应";
        g_warnUntil = now + 3000;
        Serial.println("warn shown: 没有收到回应");
        draw();
    }
    if (!g_warn.empty() && now >= g_warnUntil) {
        Serial.println("warn cleared");
        g_warn.clear();
        draw();
    }
}

void key1(bool down) {
    if (down) {
        g_key.press(millis());
        return;
    }
    switch (g_key.release()) {
        case textpress::Event::release:   // 按住说话之后松开：发送
            if (!g_held) return;          // 按了很久，但那时候不能说话，没有开始录音
            g_held = false;
            g_phase = "transcribing";
            g_lastFromMac = millis();
            draw();
            sendMessage("ptt", "up");
            break;
        case textpress::Event::tap:       // 短按：正文挪一行
            if (g_scroll.stepDown(g_lines.size(), static_cast<size_t>(kBodyRows))) draw();
            break;
        default:
            break;
    }
}

bool busy() { return g_phase == "recording"; }

void message(JsonObject obj) {
    g_lastFromMac = millis();      // Mac 还在发消息来，说明桥在跑
    const char* type = obj["t"] | "";
    const char* value = obj["v"] | "";
    if (strcmp(type, "phase") == 0) {
        g_phase = value;              // 这里不清提示。提示和“回到就绪”是一起来的，在这里清，提示刚出现就被抹掉了。
                                      // 提示由它自己的 3 秒时限、下一轮开始、或者新的回复来收
    } else if (strcmp(type, "zz") == 0) {
        g_zzOnline = strcmp(value, "online") == 0;
    } else if (strcmp(type, "busy") == 0) {
        g_zzBusy = obj["v"] | false;
    } else if (strcmp(type, "warn") == 0) {
        g_warn = obj["text"] | "";
        g_warnUntil = millis() + 3000;
        Serial.printf("warn shown: %s\n", g_warn.c_str());
    } else if (strcmp(type, "link") == 0) {         // 蓝牙连上、断开。这是主循环自己拼的内部消息
        g_linkUp = strcmp(value, "connected") == 0;
        if (!g_linkUp) {                            // 断开了，ptt up 发不出去。状态回到就绪
            g_held = false;
            g_phase = "idle";
        }
    } else if (strcmp(type, "heard") == 0) {        // 听到的这句话先占着正文区，回复来了再换掉
        g_summary.clear();
        g_warn.clear();
        setBody(std::string("你说：") + (obj["text"] | ""));
    } else if (strcmp(type, "reply") == 0) {
        g_summary = obj["summary"] | "";
        setBody(obj["body"] | "");
        Serial.printf("reply summary=%d lines=%d\n", static_cast<int>(g_summary.size()),
                      static_cast<int>(g_lines.size()));
    } else {
        return;
    }
    draw();
}

}  // namespace

App zzTalk = {"zz", "zz 对讲", enter, exit, tick, key1, busy, message};
