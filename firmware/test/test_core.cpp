#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "core/utf8.h"
#include "core/textwrap.h"
#include "core/bitmap_text.h"
#include "core/daycount.h"
#include "core/lineframer.h"
#include "core/press.h"
#include "core/textscroll.h"
#include "core/muyu_art.h"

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

void test_textwrap_display() {
    // 屏幕一行 240 列，汉字 12 列一个，所以一行放 20 个汉字，也就是 40 个显示宽度
    std::string han25;
    for (int i = 0; i < 25; ++i) han25 += "\xE4\xB8\x80";        // “一” × 25
    auto lines = textwrap::wrap(han25, 40);
    CHECK(lines.size() == 2 && lines[0].size() == 60 && lines[1].size() == 15);   // 20 个一行，剩下 5 个一行

    // 摘要只有一行：超长就截断，末尾换成省略号；有换行符的只留第一行
    CHECK(textwrap::firstLine("一二三四", 8) == "一二三四");     // 放得下，原样
    CHECK(textwrap::firstLine("一二三四五六七八九十", 8) == "一二三…");
    CHECK(textwrap::firstLine("abc def", 8) == "abc def");
    CHECK(textwrap::firstLine("abcdefgh", 8) == "abcdefgh");     // 正好放满，不截
    CHECK(textwrap::firstLine("abcdefghi", 8) == "abcdef…");    // 多一个字母：6 个字母加省略号正好 8 列
    CHECK(textwrap::firstLine("第一行\n第二行", 40) == "第一行…");
    CHECK(textwrap::firstLine("第一行\n", 40) == "第一行…");      // 就算第一行后面什么都没有，也说明被截掉了
    CHECK(textwrap::firstLine("abc", 1) == "");                  // 连省略号都放不下
    CHECK(textwrap::firstLine("", 40) == "");

    // 去掉画不出来的字符
    CHECK(textwrap::sanitize("a\r\nb\tc\x01") == "a\nb c");
    CHECK(textwrap::sanitize("\xE4\xB8\x80\x7F") == "\xE4\xB8\x80");   // 汉字留着，DEL 删掉
    CHECK(textwrap::sanitize("a\xC3\xA9") == "a\xC3\xA9");             // 两字节的字符不被拆坏

    // 行首、行尾的禁则：标点不能落在行首，左括号不能留在行尾。办法是把上一行最后一个字带到下一行，
    // 所以上一行会短一个字，带下去的字在新一行里照常占宽度
    auto punct = textwrap::wrap("一二三四，六七八九十", 8);
    CHECK(punct.size() == 3 && punct[0] == "一二三" && punct[1] == "四，六七" && punct[2] == "八九十");
    auto bracket = textwrap::wrap("一二三（五六七", 8);
    CHECK(bracket.size() == 2 && bracket[0] == "一二三" && bracket[1] == "（五六七");
    auto tiny = textwrap::wrap("一，二", 2);            // 每行只放得下一个汉字：没法调整，也不能把行搬空
    CHECK(tiny.size() == 3 && tiny[0] == "一" && tiny[1] == "，" && tiny[2] == "二");
    auto fine = textwrap::wrap("一二，四五六七", 8);     // 标点在行中间，不用动
    CHECK(fine.size() == 2 && fine[0] == "一二，四" && fine[1] == "五六七");
    auto ascii = textwrap::wrap("abcdefgh,ij", 8);       // 英文的逗号、句号同理
    CHECK(ascii.size() == 2 && ascii[0] == "abcdefg" && ascii[1] == "h,ij");
    auto kept = textwrap::wrap("汇报项目 hello world", 8);   // 原来的三条结果不能变
    CHECK(kept.size() == 3 && kept[0] == "汇报项目" && kept[1] == "hello" && kept[2] == "world");
    CHECK(textwrap::wrap("一二三四五六七", 8) == (std::vector<std::string>{"一二三四", "五六七"}));
    // 调整过之后，每一行仍然不能超宽
    for (const auto& l : punct) CHECK(textwrap::cols(l) <= 8);
    for (const auto& l : bracket) CHECK(textwrap::cols(l) <= 8);
    for (const auto& l : ascii) CHECK(textwrap::cols(l) <= 8);
}

void test_textscroll() {
    // 正文不自动滚动，由人短按 K1 一行一行往下看
    textscroll::Scroller s;
    CHECK(!s.stepDown(0, 6));                // 没有正文
    CHECK(!s.stepDown(6, 6));                // 不超过一屏：挪不动
    CHECK(!s.stepDown(3, 6));
    CHECK(!s.more(6, 6));
    CHECK(s.more(10, 6));                    // 10 行、一屏 6 行：开头还有下文
    CHECK(s.stepDown(10, 6) && s.top == 1);
    CHECK(s.stepDown(10, 6) && s.top == 2);
    CHECK(s.stepDown(10, 6) && s.top == 3);
    CHECK(s.stepDown(10, 6) && s.top == 4);  // 第 4 到 9 行是最后一屏
    CHECK(!s.more(10, 6));
    CHECK(s.stepDown(10, 6) && s.top == 0);  // 已经是最后一屏：回到开头
    s.reset();                               // 换了一段新正文，回到开头
    CHECK(s.top == 0);
    CHECK(s.stepDown(7, 6) && s.top == 1);   // 只比一屏多一行
    CHECK(s.stepDown(7, 6) && s.top == 0);
}

void test_press() {
    // 一个按键分短按和长按：按住满 hold_ms 才算长按（那一刻报一次 hold，松开时报 release）；
    // 没按够就松开算短按（报 tap）
    textpress::Press p;
    CHECK(p.release() == textpress::Event::none);         // 没按着的时候收到松开，什么也不算
    p.press(1000);
    CHECK(p.tick(1499, 500) == textpress::Event::none);   // 差 1 毫秒还不算
    CHECK(p.tick(1500, 500) == textpress::Event::hold);   // 恰好满 500 毫秒
    CHECK(p.tick(1600, 500) == textpress::Event::none);   // 长按只报一次
    CHECK(p.tick(99999, 500) == textpress::Event::none);
    CHECK(p.release() == textpress::Event::release);      // 长按之后松开
    CHECK(p.release() == textpress::Event::none);

    p.press(20000);
    CHECK(p.tick(20499, 500) == textpress::Event::none);
    CHECK(p.release() == textpress::Event::tap);          // 没按够时间就松开：短按
    CHECK(p.release() == textpress::Event::none);

    p.press(30000);
    p.release();                                          // 短按过之后马上又按下：从新的那一刻重新计时
    p.press(30001);
    CHECK(p.tick(30500, 500) == textpress::Event::none);  // 离第二次按下还差 1 毫秒
    CHECK(p.tick(30501, 500) == textpress::Event::hold);

    p.release();                                          // 主循环不一定每 10 毫秒来问一次：按了很久才来问，也要报长按
    p.press(40000);
    CHECK(p.tick(40990, 500) == textpress::Event::hold);

    const uint32_t wrap = 0xFFFFFF00u;                    // millis() 大约 49 天回绕一次
    p.release();
    p.press(wrap);
    CHECK(p.tick(wrap + 499u, 500) == textpress::Event::none);
    CHECK(p.tick(wrap + 500u, 500) == textpress::Event::hold);
}

// 一块只会记账的画布：记下画到过的最靠边的四个地方
struct BoundedCanvas {
    int minX = 1 << 30, minY = 1 << 30, maxX = -(1 << 30), maxY = -(1 << 30);
    void touch(int x, int y) {
        minX = std::min(minX, x);
        minY = std::min(minY, y);
        maxX = std::max(maxX, x);
        maxY = std::max(maxY, y);
    }
    void fillEllipse(int x, int y, int rx, int ry, uint16_t) { touch(x - rx, y - ry); touch(x + rx, y + ry); }
    void fillCircle(int x, int y, int r, uint16_t) { touch(x - r, y - r); touch(x + r, y + r); }
};

void test_daycount() {
    daycount::Counter c;
    c.setToday("2026-11-30");
    c.bump(); c.bump();
    CHECK(c.total == 2 && c.today == 2);
    c.setToday("2026-11-30");
    CHECK(c.today == 2);                      // 同一天不清零
    c.setToday("2026-12-01");
    CHECK(c.today == 0 && c.total == 2);      // 跨天清零，总计保留

    // 还不知道是哪天的时候就敲了：等 Mac 告诉日期，那几下就算那一天的，不清零
    daycount::Counter d;
    d.bump(); d.bump(); d.bump();
    d.setToday("2026-12-01");
    CHECK(d.today == 3 && d.total == 3 && d.date == "2026-12-01");
    d.setToday("");                           // 空的日期不理：不会把今天敲的清掉
    CHECK(d.today == 3 && d.date == "2026-12-01");
    d.setToday("2026-12-02");
    CHECK(d.today == 0 && d.total == 3);
}

void test_save_throttle() {
    daycount::SaveThrottle s;
    CHECK(!s.pending() && !s.timeToSave(5000));           // 还没敲过，不用存
    s.changed(1000);
    CHECK(s.pending());
    CHECK(!s.timeToSave(2999) && s.timeToSave(3000));     // 敲完 2 秒
    s.changed(2500);                                      // 2 秒还没到又敲了：从这一次重新数
    CHECK(!s.timeToSave(4499) && s.timeToSave(4500));
    s.saved();
    CHECK(!s.pending() && !s.timeToSave(99999));          // 存过之后不再催，直到下一次有变化
    const uint32_t wrap = 0xFFFFFF00u;                    // millis() 大约 49 天回绕一次
    s.changed(wrap);
    CHECK(!s.timeToSave(wrap + 1999u) && s.timeToSave(wrap + 2000u));
}

void test_muyu_art() {
    // 平时的样子和敲下去的样子，都得画在留给木鱼的那一块区域里，不能伸到右边的计数上去
    for (bool struck : {false, true}) {
        BoundedCanvas c;
        muyu_art::drawFish(c, struck);
        CHECK(c.minX >= 0 && c.minY >= 0);
        CHECK(c.maxX < muyu_art::kFishWidth && c.maxY < muyu_art::kFishHeight);
    }
}

int main() {
    test_utf8();
    test_textwrap();
    test_textwrap_display();
    test_textscroll();
    test_press();
    test_daycount();
    test_save_throttle();
    test_muyu_art();
    test_lineframer();
    test_bitmap_find();
    test_bitmap_glyph();
    test_bitmap_draw();
    printf(fails ? "有 %d 项失败\n" : "全部通过（0 项失败）\n", fails);
    return fails ? 1 : 0;
}
