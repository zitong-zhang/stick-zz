#include "ui.h"

#include <M5Unified.h>

#include "core/bitmap_text.h"

namespace ui {

int textWidth(const std::string& text, int scale) {
    return bitmap_text::width(text) * scale;
}

void text(lgfx::v1::LGFXBase& target, const std::string& text, int x, int y, uint16_t color) {
    bitmap_text::draw(text, x, y, [&target, color](int px, int py, bool on) {
        if (on) target.drawPixel(px, py, color);
    });
}

void text(const std::string& text, int x, int y, uint16_t color, int scale) {
    if (scale == 1) {
        ui::text(M5.Display, text, x, y, color);   // 写全 ui:: 是因为参数 text 把函数名遮住了
        return;
    }
    // 放大：一个点画成 scale×scale 的小方块
    bitmap_text::draw(text, 0, 0, [color, scale, x, y](int px, int py, bool on) {
        if (on) M5.Display.fillRect(x + px * scale, y + py * scale, scale, scale, color);
    });
}

void clear(int x, int y, int width, int height) {
    M5.Display.fillRect(x, y, width, height, TFT_BLACK);
}

}  // namespace ui
