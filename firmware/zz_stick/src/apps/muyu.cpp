// 电子木鱼：按 K1 敲一下，响一声，计数加一。屏幕左边是木鱼和木槌，右边是“今日”和“总计”。
//
// 日期从 Mac 来（桥每分钟发一次 time，主循环记在 g_today 里）。没连着 Mac 的时候沿用上次存下来的日期，
// 所以那阵子“今日”在跨了天之后不会自己清零，连上 Mac 之后就改正了。
//
// 计数存在 Flash 里，断电不丢。敲完 2 秒内没再敲才写进去，从这个小程序切走的时候也写一次。
// 所以敲的中间断电，最多丢最后 2 秒里的几下
#include <M5Unified.h>
#include <Preferences.h>

#include <stdio.h>
#include <string.h>
#include <string>

#include "app.h"
#include "../assets/muyu_wav.h"
#include "../core/daycount.h"
#include "../core/muyu_art.h"
#include "../ui.h"

namespace {

daycount::Counter g_count;
daycount::SaveThrottle g_save;
Preferences g_prefs;
bool g_loaded = false;            // 开机之后从 Flash 里读过一次没有
bool g_storageOk = false;         // Flash 里那一小块存储打不打得开。打不开就只在内存里数
bool g_entered = false;           // 进入之后才画屏：切换过来时，名字要先显示 800 毫秒
bool g_canDraw = false;           // 内存画布建出来了没有
bool g_struck = false;            // 屏幕上现在是“敲下去”的样子
uint32_t g_struckAt = 0;

// 木鱼先画在这块内存画布上，画完一次推到屏幕左边；数字先画在那块小画布上，再推到右边。
// 直接往屏幕上擦了再画会闪，敲得快的时候数字一下有一下没有
lgfx::v1::LGFX_Sprite g_fish;
lgfx::v1::LGFX_Sprite g_number;

constexpr const char* kStorage = "muyu";      // Flash 里那一小块存储的名字
constexpr uint32_t kSquashMillis = 110;       // “敲下去”的样子停多久

static_assert(muyu_art::kScreenWidth == ui::kWidth && muyu_art::kScreenHeight == ui::kHeight,
              "muyu_art.h 里的屏幕大小和 ui.h 的对不上");

// 把计数从 Flash 里读出来。开机之后第一次进这个小程序的时候读
void load() {
    if (g_loaded) return;
    g_loaded = true;
    g_storageOk = g_prefs.begin(kStorage, false);
    if (g_storageOk) {
        g_count.total = g_prefs.getInt("total", 0);
        g_count.today = g_prefs.getInt("today", 0);
        g_count.date = g_prefs.getString("date", "").c_str();
        g_prefs.end();
    } else {
        Serial.println("muyu: flash storage unavailable, counting in memory only");
    }
    Serial.printf("muyu loaded total=%d today=%d date=%s\n", g_count.total, g_count.today,
                  g_count.date.c_str());
}

// 把计数写进 Flash。只在做完一次节流的等待之后、或者要离开这个小程序的时候才调用
void save() {
    g_save.saved();
    if (!g_storageOk) return;
    g_prefs.begin(kStorage, false);
    g_prefs.putInt("total", g_count.total);
    g_prefs.putInt("today", g_count.today);
    g_prefs.putString("date", g_count.date.c_str());
    g_prefs.end();
    Serial.printf("muyu saved total=%d today=%d\n", g_count.total, g_count.today);
}

void ensureCanvases() {
    if (g_canDraw) return;         // 建好了。再建一次会把原来那块内存漏掉
    g_fish.setColorDepth(16);
    g_number.setColorDepth(16);
    // 内存不够的时候建不出画布。那就不画了：声音和计数照常，串口里看得见
    g_canDraw = g_fish.createSprite(muyu_art::kFishWidth, muyu_art::kFishHeight) != nullptr &&
                g_number.createSprite(muyu_art::kPanelWidth,
                                      ui::kGlyphHeight * muyu_art::kNumberScale) != nullptr;
    if (!g_canDraw) {
        g_fish.deleteSprite();
        g_number.deleteSprite();
        Serial.println("muyu: out of memory, not drawing");
    }
}

void drawFish(bool struck) {
    if (!g_canDraw) return;
    g_fish.fillScreen(TFT_BLACK);
    muyu_art::drawFish(g_fish, struck);
    g_fish.pushSprite(&M5.Display, 0, 0);
}

// 第 which 行的数字：0 是今日，1 是总计
void drawNumber(int which) {
    if (!g_canDraw) return;
    g_number.fillScreen(TFT_BLACK);
    ui::text(g_number, std::to_string(which == 0 ? g_count.today : g_count.total), 0, 0,
             which == 0 ? muyu_art::kTodayColor : muyu_art::kTotalColor, muyu_art::kNumberScale);
    g_number.pushSprite(&M5.Display, muyu_art::kPanelX, muyu_art::kNumberY[which]);
}

void draw() {
    ui::clear(0, 0, ui::kWidth, ui::kHeight);
    ui::text("今日", muyu_art::kPanelX, muyu_art::kLabelY[0], muyu_art::kLabelColor);
    ui::text("总计", muyu_art::kPanelX, muyu_art::kLabelY[1], muyu_art::kLabelColor);
    drawFish(false);
    drawNumber(0);
    drawNumber(1);
}

// 按 Mac 说的是哪一天，对一下“今日”。换了日子就从头数
void syncDate() {
    const int before = g_count.today;
    g_count.setToday(g_today);
    if (g_count.today == before) return;
    Serial.printf("muyu new day %s\n", g_count.date.c_str());
    if (g_entered) drawNumber(0);
}

void strike(uint32_t now) {
    M5.Speaker.playWav(kMuyuWav, kMuyuWavLen);
    g_count.bump();
    g_save.changed(now);
    g_struck = true;
    g_struckAt = now;
    drawFish(true);
    drawNumber(0);
    drawNumber(1);
    Serial.printf("muyu hit total=%d today=%d\n", g_count.total, g_count.today);
}

void enter() {
    load();
    syncDate();
    ensureCanvases();
    g_entered = true;
    draw();
}

void exit() {
    g_entered = false;
    g_struck = false;
    if (g_save.pending()) save();   // 敲完不到 2 秒就切走了：现在就写，不然这几下会丢
}

void tick(uint32_t now) {
    if (g_struck && now - g_struckAt >= kSquashMillis) {
        g_struck = false;
        drawFish(false);
    }
    if (g_save.timeToSave(now)) save();
}

void key1(bool down) {
    if (down) strike(millis());
}

void message(JsonObject obj) {
    if (strcmp(obj["t"] | "", "time") != 0) return;   // 桥每分钟发一次。新日期主循环已经记在 g_today 里
    syncDate();
}

}  // namespace

App muyuApp = {"muyu", "电子木鱼", enter, exit, tick, key1, nullptr, message};
