// 电子木鱼。这一步先占个位置；敲击、计数和保存放在后面（Task 13）
#include <M5Unified.h>

#include "app.h"
#include "../ui.h"

namespace {

void enter() {
    ui::clear(0, 0, ui::kWidth, ui::kHeight);
    ui::text("电子木鱼", 0, 0, TFT_WHITE);
    ui::text("（还没做）", 0, ui::kLineHeight * 2, TFT_DARKGREY);
}

}  // namespace

App muyuApp = {"muyu", "电子木鱼", enter, nullptr, nullptr, nullptr, nullptr, nullptr};
