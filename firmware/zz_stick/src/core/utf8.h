#pragma once
#include <cstdint>
namespace utf8 {
// 从 p 处解码一个码点，p 前进到下一个字符
inline uint32_t next(const char*& p) {
    uint8_t c = *p++;
    if (c < 0x80) return c;
    int n = (c >= 0xF0) ? 3 : (c >= 0xE0) ? 2 : 1;
    uint32_t cp = c & (0x3F >> n);
    for (int i = 0; i < n && (*p & 0xC0) == 0x80; ++i) cp = (cp << 6) | (*p++ & 0x3F);
    return cp;
}
// 显示宽度：ASCII 算 1，其余算 2
inline int width(uint32_t cp) { return cp < 0x80 ? 1 : 2; }
}
