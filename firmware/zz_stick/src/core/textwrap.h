#pragma once
#include <string>
#include <vector>
#include "utf8.h"
namespace textwrap {
// 按显示宽度折行。空格处优先断开；一个词放不下时才按字符硬切（中文整句没有空格，走这条）
inline std::vector<std::string> wrap(const std::string& text, int max_cols) {
    std::vector<std::string> lines;
    std::string line;
    int cols = 0;
    auto pushLine = [&]() {
        while (!line.empty() && line.back() == ' ') line.pop_back();
        lines.push_back(line);
        line.clear();
        cols = 0;
    };
    const char* p = text.c_str();
    while (*p) {
        if (*p == '\n') { pushLine(); ++p; continue; }
        if (*p == ' ') { if (cols > 0 && cols + 1 <= max_cols) { line += ' '; ++cols; } ++p; continue; }
        const char* ws = p;                       // 一个词：连续的非空格、非换行字符
        while (*p && *p != ' ' && *p != '\n') utf8::next(p);
        int w = 0;
        for (const char* q = ws; q != p;) w += utf8::width(utf8::next(q));
        if (cols > 0 && cols + w > max_cols) pushLine();
        const char* q = ws;
        while (q != p) {
            const char* s = q;
            uint32_t cp = utf8::next(q);
            int cw = utf8::width(cp);
            if (cols + cw > max_cols) pushLine();
            line.append(s, q - s);
            cols += cw;
        }
    }
    if (!line.empty() || lines.empty()) lines.push_back(line);
    return lines;
}
}
