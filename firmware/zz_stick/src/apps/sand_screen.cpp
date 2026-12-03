#include "sand_screen.h"

#include <M5Unified.h>

#include <esp32-hal-psram.h>
#include <stdio.h>
#include <string.h>

#include "../ui.h"

namespace sand_screen {
namespace {

lgfx::v1::LGFX_Sprite g_canvas;
bool g_canvasReady = false;                          // 试过建画布了没有（建失败了也算）
// 画布的像素存储：16 位色，一行 ui::kWidth 个数，从上到下按行排，黑色是 0。
// 没有画布（建不出来）的时候是空的
uint16_t* g_pixels = nullptr;
// 画布里的两个字节是不是交换着存的。库在 16 位色的画布里按“高字节在前”存，照内存里的顺序写，
// 黄褐色就会被读成绿色（2026-12-01 真机上出过）。所以建好画布先画一个颜色已知的点，读回来定这个值
bool g_swapBytes = false;
uint32_t g_pushMicros = 0;

uint16_t colorOf(uint8_t kind) {
    return kind == 0 ? static_cast<uint16_t>(TFT_BLACK) : kind == 1 ? kSandLight : kSandDark;
}

// 画第 index 格
void paint(int index, uint8_t kind) {
    const int px = (index % kCols) * kCell, py = (index / kCols) * kCell;
    if (!g_pixels) {
        M5.Display.fillRect(px, py, kCell, kCell, colorOf(kind));
        return;
    }
    const uint16_t color = colorOf(kind);
    uint16_t* p = g_pixels + py * ui::kWidth + px;
    p[0] = p[1] = p[ui::kWidth] = p[ui::kWidth + 1] = g_swapBytes ? __builtin_bswap16(color) : color;
}

// 把画布整块推到屏幕。没有画布的时候（格子已经直接画到屏幕上了）什么都不做。
// 只推变了的那几行试过，反而慢两倍多：屏幕设了横屏旋转，图形库对不是整块的图像只能一个像素一个像素地转着拷
void flush() {
    const uint32_t started = micros();
    if (g_pixels) g_canvas.pushSprite(&M5.Display, 0, 0);
    g_pushMicros = micros() - started;
}

}  // namespace

void begin() {
    if (g_canvasReady) return;
    g_canvasReady = true;
    // 画布要 65KB。另外两个小程序的画布已经占了内部内存，这块尽量放到 PSRAM 里
    const bool psram = psramFound();
    g_canvas.setPsram(psram);
    g_canvas.setColorDepth(16);
    if (g_canvas.createSprite(ui::kWidth, ui::kHeight)) {
        g_pixels = static_cast<uint16_t*>(g_canvas.getBuffer());
        // 探一下画布里的字节序
        g_canvas.fillRect(0, 0, 1, 1, kSandLight);
        const uint16_t raw = g_pixels[0];
        if (raw == kSandLight) {
            g_swapBytes = false;
        } else if (raw == __builtin_bswap16(kSandLight)) {
            g_swapBytes = true;
        } else {                       // 两种都不是：不认识这个画布的存法，不直接写它
            g_canvas.deleteSprite();
            g_pixels = nullptr;
        }
    }
    Serial.printf("sand: psram=%d canvas=%s swapped=%d free=%u\n", psram,
                  g_pixels ? "ok" : "unavailable, drawing to screen", g_swapBytes, ESP.getFreeHeap());
}

void drawAll(const SandField& sand) {
    if (g_pixels) {
        memset(g_pixels, 0, ui::kWidth * ui::kHeight * sizeof(uint16_t));
    } else {
        M5.Display.fillScreen(TFT_BLACK);      // 屏幕上原来是别的小程序的画面
    }
    // 整屏画一遍。铺沙的时候已经把“屏幕上现在的样子”设成和“现在的样子”一样了，
    // 所以下一帧不会把满屏的格子都当成变了的再画一遍
    for (size_t k = 0; k < sand.cells.size(); ++k) {
        if (sand.cells[k] != 0) paint(static_cast<int>(k), sand.cells[k]);
    }
    flush();
}

void drawChanges(SandField& sand) {
    // 哪些格子变了由网格说了算（它记着上次报告出去时的样子）。这里只管画
    const bool changed = sand.reportChanges([](int index, uint8_t kind) { paint(index, kind); });
    if (changed) {
        flush();
    } else {
        g_pushMicros = 0;              // 没有变化：什么都没推
    }
}

uint32_t pushMicros() { return g_pushMicros; }

}  // namespace sand_screen
