#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "core/utf8.h"
#include "core/textwrap.h"
#include "core/bitmap_text.h"
#include "core/lineframer.h"

static int fails = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++fails; } } while (0)

void test_utf8() {
    const char* s = "a中😀";
    std::vector<uint32_t> cps;
    const char* p = s;
    while (*p) cps.push_back(utf8::next(p));
    CHECK(cps.size() == 3);
    CHECK(cps[0] == 'a' && cps[1] == 0x4E2D && cps[2] == 0x1F600);
    CHECK(utf8::width(0x4E2D) == 2 && utf8::width('a') == 1 && utf8::width(0x1F600) == 2);
}

void test_textwrap() {
    auto lines = textwrap::wrap("汇报项目 hello world", 8);   // 每行 8 列
    CHECK(lines.size() == 3);
    CHECK(lines[0] == "汇报项目");
    CHECK(lines[1] == "hello");
    CHECK(lines[2] == "world");
    auto hard = textwrap::wrap("一二三四五六七", 8);          // 中文整句没有空格，按字符硬切
    CHECK(hard.size() == 2 && hard[0] == "一二三四" && hard[1] == "五六七");
    auto nl = textwrap::wrap("a\nb", 8);                      // 换行符保留
    CHECK(nl.size() == 2 && nl[0] == "a" && nl[1] == "b");
}

void test_bitmap_find() {
    const uint32_t cps[] = {0x20, 0x41, 0x4E2D, 0x1F600};
    CHECK(bitmap_text::find(cps, 4, 0x20) == 0);            // 找得到
    CHECK(bitmap_text::find(cps, 4, 0x41) == 1);
    CHECK(bitmap_text::find(cps, 4, 0x4E2D) == 2);
    CHECK(bitmap_text::find(cps, 4, 0x1F600) == 3);
    CHECK(bitmap_text::find(cps, 4, 0x42) == -1);           // 找不到
    CHECK(bitmap_text::find(cps, 4, 0x4E2C) == -1);
    CHECK(bitmap_text::find(cps, 4, 0x1F601) == -1);
    CHECK(bitmap_text::find(nullptr, 0, 0x41) == -1);       // 空表
}

void test_bitmap_glyph() {
    // 按格式定义逐位打包 12 行各 12 位（第 r 行第 c 列是第 r*12+c 位，从高位数起），用来造测试字模
    auto pack = [](const std::array<uint16_t, 12>& rows) {
        std::array<uint8_t, 18> out{};
        for (int r = 0; r < 12; ++r)
            for (int c = 0; c < 12; ++c)
                if (rows[r] & (0x800 >> c)) out[(r * 12 + c) / 8] |= 0x80 >> ((r * 12 + c) % 8);
        return out;
    };
    std::array<uint16_t, 12> diag{};                        // 对角线，外加右下角
    for (int r = 0; r < 12; ++r) diag[r] = 0x800 >> r;
    diag[11] |= 1;
    auto g = pack(diag);
    std::vector<std::pair<int, int>> pts;
    auto put = [&](int x, int y, bool on) { if (on) pts.emplace_back(x, y); };
    bitmap_text::glyph(g.data(), 12, 3, 4, put);
    CHECK(pts.size() == 12);
    for (const auto& p : pts) {
        CHECK(p.first - 3 == p.second - 4 || (p.first == 14 && p.second == 15));   // 落在对角线或右下角上
    }
    bool corner = false;
    for (const auto& p : pts) corner = corner || (p.first == 3 && p.second == 4);
    CHECK(corner);                                          // 左上角那一行那一列都画到了
    std::array<uint16_t, 12> onlyRight{};                   // 只有第 5 列
    for (int r = 0; r < 12; ++r) onlyRight[r] = 0x800 >> 5;
    g = pack(onlyRight);
    pts.clear();
    bitmap_text::glyph(g.data(), 6, 0, 0, put);             // ASCII 只画左边 6 列：第 5 列要画到
    CHECK(pts.size() == 12 && pts[0].first == 5);
    std::array<uint16_t, 12> beyond{};
    for (int r = 0; r < 12; ++r) beyond[r] = 0x001;         // 只有第 11 列
    g = pack(beyond);
    pts.clear();
    bitmap_text::glyph(g.data(), 6, 0, 0, put);
    CHECK(pts.empty());                                     // ASCII 格子外的列不画
}

void test_bitmap_draw() {
    std::vector<std::pair<int, int>> pts;
    auto put = [&](int x, int y, bool on) { if (on) pts.emplace_back(x, y); };
    auto inside = [&](int x0, int x1, int y0, int y1) {
        for (const auto& p : pts) CHECK(p.first >= x0 && p.first < x1 && p.second >= y0 && p.second < y1);
    };
    int x = bitmap_text::draw("a", 0, 0, put);
    CHECK(x == 6 && !pts.empty());                          // ASCII 占 6 列
    inside(0, 6, 0, 12);
    pts.clear();
    x = bitmap_text::draw("中", 0, 0, put);
    CHECK(x == 12 && !pts.empty());                         // 汉字占 12 列
    inside(0, 12, 0, 12);
    pts.clear();
    x = bitmap_text::draw("\xF0\x9F\x98\x80", 0, 0, put);   // 😀 不在字库里：画方框
    CHECK(x == 12 && pts.size() == 48);                    // 边框的四个角各画两次
    std::sort(pts.begin(), pts.end());
    CHECK(std::unique(pts.begin(), pts.end()) - pts.begin() == 44);   // 去重后正好是 12×12 的边框
    pts.clear();
    x = bitmap_text::draw("ab中", 3, 4, put);
    CHECK(x == 3 + 6 + 6 + 12);                             // 光标依次往后推
    inside(3, x, 4, 16);
    CHECK(bitmap_text::draw("", 9, 0, put) == 9);           // 空串不动
    CHECK(bitmap_text::width("") == 0);                     // 宽度：ASCII 6 列，其余 12 列
    CHECK(bitmap_text::width("ab") == 12);
    CHECK(bitmap_text::width("ab中") == 24);
    CHECK(bitmap_text::width("\xF0\x9F\x98\x80") == 12);    // 不在字库里的也按 12 列算，和画方框时一致
}

void test_lineframer() {
    lineframer::LineFramer f;
    auto feed = [&](const char* s) { return f.feed(reinterpret_cast<const uint8_t*>(s), strlen(s)); };
    auto a = feed("{\"t\":\"ptt\",\"v\":\"do");          // 半条消息，还没换行
    CHECK(a.empty());
    auto b = feed("wn\"}\n{\"t\":\"x\"}\n{\"t\"");
    CHECK(b.size() == 2);
    CHECK(b[0] == "{\"t\":\"ptt\",\"v\":\"down\"}");
    CHECK(b[1] == "{\"t\":\"x\"}");
    auto cs = lineframer::chunks("abcdef", 4);
    CHECK(cs.size() == 2 && cs[0] == "abcd" && cs[1] == "ef\n");
}

int main() {
    test_utf8();
    test_textwrap();
    test_lineframer();
    test_bitmap_find();
    test_bitmap_glyph();
    test_bitmap_draw();
    printf(fails ? "有 %d 项失败\n" : "全部通过（0 项失败）\n", fails);
    return fails ? 1 : 0;
}
