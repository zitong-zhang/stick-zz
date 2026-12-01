// 沙子。这一步先占个位置；沙粒的流动放在后面（Task 14）
#include <M5Unified.h>

#include "app.h"
#include "../ui.h"

namespace {

void enter() {
    ui::clear(0, 0, ui::kWidth, ui::kHeight);
    ui::text("沙子", 0, 0, TFT_WHITE);
    ui::text("（还没做）", 0, ui::kLineHeight * 2, TFT_DARKGREY);
}

}  // namespace

App sandApp = {"sand", "沙子", enter, nullptr, nullptr, nullptr, nullptr, nullptr};
