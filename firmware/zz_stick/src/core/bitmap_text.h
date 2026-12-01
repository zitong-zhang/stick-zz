#pragma once
#include <functional>
// Arduino 构建时头文件的搜索路径里只有 sketch 根目录，所以这里用相对于本文件的路径
#include "utf8.h"
#include "../assets/font_cn_12.h"

namespace bitmap_text {
constexpr int kGlyphBytes = 18;    // 每字 12 行，每行 12 位，连续存放
constexpr int kGlyphSize = 12;
constexpr int kAsciiCols = 6;

// 码点升序表里找 cp，返回下标，找不到返回 -1
inline int find(const uint32_t* cps, uint16_t n, uint32_t cp) {
    int lo = 0, hi = static_cast<int>(n) - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (cps[mid] == cp) return mid;
        if (cps[mid] < cp) lo = mid + 1; else hi = mid - 1;
    }
    return -1;
}

// 这行字画出来占多少列：ASCII 6 列，其余 12 列。要在屏幕上居中时，用它来算起点的 x
inline int width(const std::string& text) {
    int w = 0;
    const char* p = text.c_str();
    while (*p) w += kAsciiCols * utf8::width(utf8::next(p));
    return w;
}

// 画一个字。g 指向它的 18 字节：每 3 字节是相邻两行，各 12 位，高位在左。只画左边 cols 列。
template <typename Put>
inline void glyph(const uint8_t* g, int cols, int x, int y, Put put) {
    for (int r = 0; r < kGlyphSize; r += 2) {
        uint32_t both = (static_cast<uint32_t>(g[0]) << 16) | (g[1] << 8) | g[2];
        g += 3;
        for (int half = 0; half < 2; ++half) {
            uint16_t bits = half ? (both & 0x0FFF) : (both >> 12);
            for (int col = 0; col < cols; ++col)
                if (bits & (0x0800 >> col)) put(x + col, y + r + half, true);
        }
    }
}

// 画一行 12 像素的字。put(x, y, on) 画一个点。返回画完后光标的 x。
// ASCII 占 6 列，其余占 12 列；缺字画一个方框。
template <typename Put>
inline int draw(const std::string& text, int x, int y, Put put) {
    const char* p = text.c_str();
    while (*p) {
        uint32_t cp = utf8::next(p);
        int idx = find(kFontCodepoints, kFontCount, cp);
        int cols = (cp < 0x80) ? kAsciiCols : kGlyphSize;
        if (idx >= 0) {
            glyph(kFontBitmaps + static_cast<size_t>(idx) * kGlyphBytes, cols, x, y, put);
        } else {
            for (int i = 0; i < 12; ++i) { put(x + i, y, true); put(x + i, y + 11, true); put(x, y + i, true); put(x + 11, y + i, true); }
        }
        x += cols;
    }
    return x;
}
}
