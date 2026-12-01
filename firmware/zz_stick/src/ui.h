#pragma once
#include <cstdint>
#include <string>

// 屏幕上的字和清屏。12 像素的点阵字（core/bitmap_text.h）。
// 画字的函数只在 ui.cpp 里调用字库，别处一律用这里声明的函数：画字是个模板，哪个文件调用它，
// 那个文件就会带上自己的一份字库（135KB）。
namespace ui {
constexpr int kWidth = 240;              // 横屏
constexpr int kHeight = 135;
constexpr int kGlyphHeight = 12;         // 字高
constexpr int kLineGap = 4;              // 行与行之间空出的高度
constexpr int kLineHeight = kGlyphHeight + kLineGap;   // 一行占 16 像素

// 这行字画出来占多少列。scale 是放大倍数
int textWidth(const std::string& text, int scale = 1);
// 画一行字，只画字上的点，不擦底下原有的内容
void text(const std::string& text, int x, int y, uint16_t color, int scale = 1);
// 擦成黑色
void clear(int x, int y, int width, int height);
}  // namespace ui
