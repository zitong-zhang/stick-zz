#pragma once
#include <string>
#include <vector>
#include "utf8.h"
namespace textwrap {
// 这个字符不能出现在行首：逗号、句号、右括号、右引号这类
inline bool noLineStart(uint32_t cp) {
    switch (cp) {
        case ',': case '.': case ';': case ':': case '!': case '?': case ')': case ']': case '}':
        case U'、': case U'。': case U'，': case U'；': case U'：': case U'！': case U'？':
        case U'）': case U'】': case U'》': case U'〉': case U'」': case U'』':
        case U'”': case U'’': case U'…': case U'·': case U'—': case U'℃':
            return true;
        default:
            return false;
    }
}

// 这个字符不能留在行尾：左括号、左引号这类
inline bool noLineEnd(uint32_t cp) {
    switch (cp) {
        case '(': case '[': case '{':
        case U'（': case U'【': case U'《': case U'〈': case U'「': case U'『': case U'“': case U'‘':
            return true;
        default:
            return false;
    }
}

// 字符串最后一个字符的码点。UTF-8 里一个字符的后续字节都是以 10 开头的，所以从最后一个字节往前，
// 停在第一个不是这种的字节上，那就是这个字符的起始字节
inline uint32_t lastCodepoint(const std::string& s) {
    if (s.empty()) return 0;
    size_t i = s.size() - 1;
    while (i > 0 && (static_cast<uint8_t>(s[i]) & 0xC0) == 0x80) --i;
    const char* p = s.c_str() + i;
    return utf8::next(p);
}

// 按显示宽度折行。空格处优先断开；一个词放不下时才按字符硬切（中文整句没有空格，走这条）。
// 硬切的时候按中文排版的习惯挑断点：不让标点落在行首，不让左括号留在行尾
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
        size_t last_start = line.size();          // line 的最后一个字符从哪儿开始
        while (q != p) {
            const char* s = q;
            uint32_t cp = utf8::next(q);
            int cw = utf8::width(cp);
            if (cols + cw > max_cols) {
                // 要换行了。下一个字符不能出现在行首，或者当前行最后一个字符不能留在行尾，
                // 就把最后一个字符带到下一行去。前提是带走了之后当前行还有字
                std::string carry;
                int carry_cols = 0;
                if (last_start > 0 && (noLineStart(cp) || noLineEnd(lastCodepoint(line)))) {
                    carry = line.substr(last_start);
                    carry_cols = utf8::width(lastCodepoint(line));
                    cols -= carry_cols;
                    line.erase(last_start);
                }
                pushLine();
                line = carry;                     // 带下去的字符要从新一行的宽度里算起
                cols = carry_cols;
                last_start = 0;
            }
            last_start = line.size();
            line.append(s, q - s);
            cols += cw;
        }
    }
    if (!line.empty() || lines.empty()) lines.push_back(line);
    return lines;
}

// 这段文字显示出来占多少列的宽度：ASCII 算 1，其余算 2。换行符也算 1
inline int cols(const std::string& text) {
    int n = 0;
    const char* p = text.c_str();
    while (*p) n += utf8::width(utf8::next(p));
    return n;
}

// 只留第一行，并且显示宽度不超过 max_cols。真的被截短了的话，末尾换成省略号（“…”占 2 列）
inline std::string firstLine(const std::string& text, int max_cols) {
    size_t cut = text.find('\n');
    std::string line = text.substr(0, cut);
    if (max_cols < 2) return "";
    if (cut == std::string::npos && cols(line) <= max_cols) return line;   // 放得下，原样
    std::string out;
    const char* p = line.c_str();
    while (*p) {
        const char* s = p;
        int w = utf8::width(utf8::next(p));
        if (cols(out) + w > max_cols - 2) break;          // 给省略号留出 2 列
        out.append(s, p - s);
    }
    return out + "\xE2\x80\xA6";
}

// 去掉屏幕上画不出来的字符：回车和别的控制字符删掉，制表符换成空格。换行符留着
inline std::string sanitize(const std::string& text) {
    std::string out;
    const char* p = text.c_str();
    while (*p) {
        const char* s = p;
        uint32_t cp = utf8::next(p);
        if (cp == '\t') {
            out += ' ';
        } else if (cp == '\n' || (cp >= 0x20 && cp != 0x7F)) {
            out.append(s, p - s);
        }
    }
    return out;
}
}
