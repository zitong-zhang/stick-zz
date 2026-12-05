#include <algorithm>
#include <array>
#include <cmath>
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
#include "core/sand.h"
#include "core/sand_sound.h"
#include "assets/sand_wav.h"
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

// ---------- 沙子 ----------

// 跑一屏沙，读数走 Tilt，和小程序一条路
struct SandRun {
    sand::Field<> field{120, 67};                   // <>：用默认的内存分配器
    sand::Tilt tilt;
    float rx = 0.97f, ry = -0.03f;          // 现在的读数（单位 g）
    int kicks = 0;                          // 到现在为止认出被甩了几下

    bool flat = false;                      // 现在的读数算不算平放（平放着沙是被就地按停的，下面的检查不适用）
    void one() {                            // 一帧
        tilt.update(rx, ry);
        kicks += tilt.kick;
        field.frame(tilt.gx, tilt.gy, tilt.kick);
        // 除了平放，任何时刻都不该有“现在就能动、可是不在名单上”的停着的沙：
        // 有，就说明有该动的沙没被叫醒，只是在等别的沙落过来把它挡住
        // 平放和小程序里用的是同一个标准（重力分量不到 0.3g）。慢慢转过去的时候会路过一小段“平放”，那时候沙被就地按停
        if (!flat && std::sqrt(tilt.gx * tilt.gx + tilt.gy * tilt.gy) >= 0.3f && field.unscheduled(tilt.gx, tilt.gy) != 0) {
            printf("  有 %d 粒停着的沙现在就能动，可不在名单上（读数 %+.2f, %+.2f）\n", field.unscheduled(tilt.gx, tilt.gy), rx, ry);
            CHECK(false);
            flat = true;                    // 已经报过了，别每一帧都刷屏
        }
    }
    // 用 frames 帧把读数匀速……转到新姿势（先慢后快再慢）。12 帧大约 0.4 秒
    void turn(float ax, float ay, int frames = 12) {
        const float fx = rx, fy = ry;
        for (int i = 1; i <= frames; ++i) {
            const float t = (std::cos(3.14159265f * (1.0f - static_cast<float>(i) / frames)) + 1.0f) * 0.5f;
            rx = fx + (ax - fx) * t;
            ry = fy + (ay - fy) * t;
            one();
        }
    }
    // 停稳了没有：在空中的、上一步挪过的都没有了，也没有该动却没被叫醒的
    bool settled() const { return field.flyingCount == 0 && field.awake == 0 && field.restless(tilt.gx, tilt.gy) == 0; }
    // 保持现在的姿势，直到沙都停稳。返回用了几帧；没停返回 -1。
    // lyingFlat：现在是不是平放着。平放着沙是被就地按停的，前面空着也不动，所以只看是不是都不动弹了
    int settle(int maxFrames, bool lyingFlat = false) {
        for (int f = 1; f <= maxFrames; ++f) {
            one();
            if (lyingFlat ? (field.flyingCount == 0 && field.awake == 0) : settled()) return f;
        }
        if (!lyingFlat && field.flyingCount == 0 && field.awake == 0) {
            printf("  沙看着是停了，可还有 %d 粒能动（没被叫醒）\n", field.restless(tilt.gx, tilt.gy));
        }
        return -1;
    }
    void hold(int frames) { for (int i = 0; i < frames; ++i) one(); }
    std::pair<double, double> centroid() const {
        long sx = 0, sy = 0;
        for (const sand::Grain& g : field.grains) { sx += g.x; sy += g.y; }
        const double n = static_cast<double>(field.grains.size()) * 256.0;
        return {sx / n, sy / n};
    }
    // 现在每一格是什么（每走一步之后要重新算一遍）
    const std::vector<uint8_t>& picture() {
        field.rasterize();
        return field.cells;
    }
    int rows() {                            // 有沙的行数（先把每粒沙画到格子上再数）
        picture();
        int r = 0;
        for (int y = 0; y < field.h; ++y) {
            bool any = false;
            for (int x = 0; x < field.w; ++x) any = any || field.cells[static_cast<size_t>(y) * field.w + x] != 0;
            r += any;
        }
        return r;
    }
    int rowLoad(int y) const {              // 这一行有多少格有沙
        int n = 0;
        for (int x = 0; x < field.w; ++x) n += field.cells[static_cast<size_t>(y) * field.w + x] != 0;
        return n;
    }
};

// 检查一屏沙自洽：沙粒一粒不少、都在屏幕里；停着的沙都在 owner 里登记了，登记的格数和停着的沙粒一样多；
// 数出来的在空中的粒数和记着的一样
void sandCheck(const SandRun& run, int expected) {
    const auto& f = run.field;
    if (static_cast<int>(f.grains.size()) != expected) { printf("  沙粒 %d 粒，应该 %d 粒\n", static_cast<int>(f.grains.size()), expected); CHECK(false); }
    int stopped = 0, outside = 0, unregistered = 0;
    for (const sand::Grain& g : f.grains) {
        const int px = g.x >> 8, py = g.y >> 8;
        outside += px < 0 || px >= f.w || py < 0 || py >= f.h;
        if (g.flying) continue;
        ++stopped;
        unregistered += !f.occupied(px, py);
    }
    CHECK(outside == 0);                                   // 没有跑到屏幕外面
    CHECK(unregistered == 0);                              // 停着的沙都登记了
    if (f.registered() != stopped) { printf("  登记了 %d 格，停着的沙 %d 粒\n", f.registered(), stopped); CHECK(false); }
    CHECK(f.airborneTotal() == static_cast<int>(f.grains.size()) - stopped);
    const int lineErrors = f.lineErrors();            // 每条线的位图（哪些格子空着）和实际一样
    if (lineErrors) printf("  有 %d 格的位图和实际对不上（位图里记着空的可不空，或者反过来）\n", lineErrors);
    CHECK(lineErrors == 0);
}

// 沙子的声音是脚本合成的 WAV。查它是 playWav 认的那种（22.05kHz、16 位、单声道、带 44 字节的文件头）、长度对得上、
// 峰值不那么满也不太小、首尾接得上（循环点上那一步的跳变不比整段里一般的跳变大——接不上的话每转一圈「咔」一下）
void checkSandWav(const uint8_t* wav, unsigned int len, const char* name) {
    CHECK(len > 44);
    const auto u32 = [wav](int at) { return wav[at] | wav[at + 1] << 8 | wav[at + 2] << 16 | static_cast<unsigned>(wav[at + 3]) << 24; };
    const auto u16 = [wav](int at) { return wav[at] | wav[at + 1] << 8; };
    CHECK(memcmp(wav, "RIFF", 4) == 0 && memcmp(wav + 8, "WAVEfmt ", 8) == 0);
    CHECK(u16(20) == 1 && u16(22) == 1);                 // PCM、单声道
    CHECK(u32(24) == 22050);                             // 采样率
    CHECK(u16(34) == 16);                                // 16 位
    CHECK(memcmp(wav + 36, "data", 4) == 0);
    CHECK(static_cast<int>(u32(40)) == static_cast<int>(len) - 44);
    const int samples = (static_cast<int>(len) - 44) / 2;
    CHECK(samples == 22050 * 8 / 5);                     // 1.6 秒
    std::vector<int> v(static_cast<size_t>(samples));
    for (int i = 0; i < samples; ++i) v[static_cast<size_t>(i)] = static_cast<short>(wav[44 + 2 * i] | wav[45 + 2 * i] << 8);
    int peak = 0;
    long long energy = 0;
    for (int s : v) {
        peak = std::max(peak, std::abs(s));
        energy += 1LL * s * s;
    }
    if (peak <= 32767 * 55 / 100 || peak >= 32767 * 72 / 100) printf("  %s：峰值 %d\n", name, peak);
    CHECK(peak > 32767 * 55 / 100 && peak < 32767 * 72 / 100);
    const double rms = std::sqrt(static_cast<double>(energy) / samples);
    if (rms < 32767 * 0.12) printf("  %s：均方根 %.0f\n", name, rms);
    CHECK(rms >= 32767 * 0.12);                          // 不能小得只剩几颗「嗒」
    int biggest = 0;
    for (int i = 1; i < samples; ++i) biggest = std::max(biggest, std::abs(v[static_cast<size_t>(i)] - v[static_cast<size_t>(i) - 1]));
    const int seam = std::abs(v[0] - v[static_cast<size_t>(samples) - 1]);
    if (seam > biggest) printf("  %s：循环接缝跳了 %d，整段里最大 %d\n", name, seam, biggest);
    CHECK(seam <= biggest);
}

void test_sand_wav() {
    checkSandWav(kSandWav, kSandWavLen, "细沙");
}

// 落下、颠倒：有加速、整块同时启动、散得开、落得定
void test_sand_fall() {
    SandRun run;
    run.field.scatter(20261202u, 0.35f);
    const int n = static_cast<int>(run.field.grains.size());
    CHECK(n > 2600 && n < 3000);                           // 三成半左右
    sandCheck(run, n);
    CHECK(run.field.flyingCount == 0);
    int light = 0;
    for (uint8_t v : run.field.cells) light += v == 1;
    CHECK(light > 0 && light < n);                         // 两种颜色都有

    // 立着：第一帧里整层同时启动，质心先慢后快
    double last = run.centroid().second;
    double move[6] = {0, 0, 0, 0, 0, 0};
    int started = 0, mostAir = 0, mostRows = 0;
    for (int i = 0; i < 6; ++i) {
        run.one();
        if (i == 0) started = run.field.flyingCount;
        mostAir = std::max(mostAir, run.field.flyingCount);
        run.picture();
        mostRows = std::max(mostRows, run.rows());
        const double now = run.centroid().second;
        move[i] = now - last;
        last = now;
    }
    sandCheck(run, n);
    CHECK(started > n * 9 / 10);                           // 一帧之内几乎全部起飞
    CHECK(mostAir > n * 9 / 10);
    CHECK(move[0] < move[3] && move[1] < move[3]);         // 头两帧比第四帧慢：在加速
    const int settled = run.settle(400);
    CHECK(settled >= 0 && settled < 40);                   // 一秒多落定（2 格时量出来 21 帧，1 格时是 42 帧）
    sandCheck(run, n);
    CHECK(run.centroid().second > 67 * 0.6);               // 都落到了下面
    CHECK(run.rowLoad(66) > 120 * 9 / 10);                 // 最底下那一行基本铺满
    run.picture();
    const int rowsStill = run.rows();
    run.hold(20);                                          // 停住之后不动
    CHECK(run.field.awake == 0 && run.field.flyingCount == 0);

    // 颠倒：整层同时启动，下落中散开，落到对面停住
    run.turn(-0.97f, 0.0f);
    sandCheck(run, n);
    CHECK(run.field.flyingCount > n * 9 / 10);             // 转完的时候整层都在空中
    mostRows = 0;
    for (int i = 0; i < 16; ++i) {
        run.one();
        mostRows = std::max(mostRows, run.rows());
        sandCheck(run, n);
    }
    if (mostRows <= rowsStill + 13) printf("  颠倒时最厚 %d 行，落定时 %d 行\n", mostRows, rowsStill);
    CHECK(mostRows > rowsStill + 13);                      // 下落中比落定时厚得多：散开了（2 格时量出来 46 行对 30 行，1 格时 48 对 28）。
                                                            // （每粒沙的最快速度都设成一样的话，只厚 8 行左右）
    const int flipped = run.settle(400);
    CHECK(flipped >= 0 && flipped < 40);                   // 2 格时量出来转完 20 帧落定
    sandCheck(run, n);
    CHECK(run.centroid().second < 67 * 0.4);               // 都到了上面
    CHECK(run.rows() <= rowsStill + 3);                    // 落定之后又是一层
}

// 转过去：沙朝低处流，流完停住
void test_sand_turn() {
    SandRun run;
    run.field.scatter(20261202u, 0.35f);
    const int n = static_cast<int>(run.field.grains.size());
    CHECK(run.settle(400) >= 0);
    run.turn(0.0f, -0.90f);                                // 重力向左
    int frames = run.settle(600);
    CHECK(frames >= 0 && frames < 150);                     // 2 格时量出来 81 帧
    sandCheck(run, n);
    CHECK(run.centroid().first < 60);                      // 都流到了左边
    run.turn(-0.97f, 0.0f);                                // 向上
    frames = run.settle(600);
    CHECK(frames >= 0 && frames < 150);                     // 78 帧
    sandCheck(run, n);
    CHECK(run.centroid().second < 33);
    run.turn(-0.08f, 0.90f);                               // 向右。这是连着转的第三次，沙块的位置最不顺，流得最慢
    frames = run.settle(600);
    CHECK(frames >= 0 && frames < 200);                    // 117 帧
    sandCheck(run, n);
    CHECK(run.centroid().first > 60);
    run.turn(0.97f, -0.03f);                               // 向下
    frames = run.settle(600);
    CHECK(frames >= 0 && frames < 150);                     // 63 帧
    sandCheck(run, n);
    CHECK(run.centroid().second > 33);
}

// 不该动的时候不动：停稳之后、平放、小角度
void test_sand_still() {
    SandRun run;
    run.field.scatter(20261202u, 0.35f);
    const int n = static_cast<int>(run.field.grains.size());
    CHECK(run.settle(400) >= 0);
    run.hold(30);
    CHECK(run.field.awake == 0 && run.field.flyingCount == 0);   // 停稳之后一步都不走
    CHECK(run.settled());

    // 倾斜 10 度：不到 12 度，不当作方向变了
    const std::vector<uint8_t> before = run.picture();
    run.turn(0.955f, 0.17f);
    run.hold(30);
    CHECK(run.picture() == before);
    sandCheck(run, n);

    // 平放：不动，也不会把沙甩乱
    const auto beforeFlat = run.centroid();
    run.flat = true;                                      // 转过去的半路上平滑后的重力会路过“平放”
    run.turn(0.05f, 0.05f);
    run.hold(30);
    CHECK(std::sqrt(run.tilt.gx * run.tilt.gx + run.tilt.gy * run.tilt.gy) < 0.3f);   // 确实到了平放
    const auto afterFlat = run.centroid();
    CHECK(std::fabs(afterFlat.first - beforeFlat.first) < 3 && std::fabs(afterFlat.second - beforeFlat.second) < 3);
    run.hold(30);
    CHECK(run.field.awake == 0 && run.field.flyingCount == 0);
    CHECK(run.settled());                                   // 平放之前是停稳的：平放着也不会突然有沙能动
    sandCheck(run, n);

    // 再立起来：沙回到下面
    run.flat = false;
    run.turn(0.97f, -0.03f);
    CHECK(run.settle(400) >= 0);
    sandCheck(run, n);
    CHECK(run.centroid().second > 67 * 0.6);

    // 正在乱动的时候平放：在空中的沙就地停下，不会因为没有重力一直漂，也不会停了又起来。
    // 甩过去、紧接着就平放：刚落下来的沙排着队要再看一眼，这时候不该再看了
    run.flat = false;
    run.rx = -2.0f; run.ry = 0.5f;                         // 读数猛地翻过去：算甩了一下；平滑后的重力也跟着小下去，这一帧就到了平放
    run.one();
    CHECK(run.kicks == 1 && run.field.flyingCount > n * 9 / 10);   // 甩了一下，九成以上都在空中
    run.flat = true;
    run.rx = 0.05f; run.ry = 0.05f;
    run.one();
    CHECK(std::sqrt(run.tilt.gx * run.tilt.gx + run.tilt.gy * run.tilt.gy) < 0.3f);   // 确实是平放
    sandCheck(run, n);
    CHECK(run.field.flyingCount == 0 && run.field.awake == 0);
    // 平放着，每一帧走完都得是停着的。就算一帧里飞不满一格、画面上看不出来，模拟也该是停着的，不空转
    for (int i = 0; i < 20; ++i) {
        run.one();
        if (run.field.flyingCount != 0 || run.field.awake != 0) { printf("  平放着，第 %d 帧走完还有 %d 粒在空中、%d 粒在动\n", i, run.field.flyingCount, run.field.awake); }
        CHECK(run.field.flyingCount == 0 && run.field.awake == 0);
    }
    const std::pair<double, double> held = run.centroid();
    run.hold(30);
    CHECK(run.centroid() == held);
}

// 甩一下：沙散开，落定之后还是那么多
void test_sand_kick() {
    SandRun run;
    run.field.scatter(20261202u, 0.35f);
    const int n = static_cast<int>(run.field.grains.size());
    CHECK(run.settle(400) >= 0);
    CHECK(run.kicks == 0);
    run.field.p.steps = 1;                                  // 甩的这一帧拆成三步看：沙飞得快，一帧走完已经有几百粒撞到边落回去了
    run.rx = 2.5f; run.ry = 0.3f;                          // 读数跳了
    run.one();
    CHECK(run.kicks == 1);
    CHECK(run.field.flyingCount > n * 9 / 10);              // 九成以上抛到空中（这一步里已经有几十粒撞到边落回去了）
    run.one();
    run.one();                                             // 这一帧剩下的两步
    run.field.p.steps = 3;
    for (int i = 0; i < 10; ++i) {
        run.rx = -2.5f; run.ry = 0.3f; run.one();
        run.rx = 2.5f; run.ry = 0.3f; run.one();
        sandCheck(run, n);
    }
    run.turn(0.97f, -0.03f);
    const int frames = run.settle(600);
    CHECK(frames >= 0 && frames < 200);
    sandCheck(run, n);
    CHECK(run.centroid().second > 67 * 0.55);              // 落回了下面
}

// 屏幕模型：每帧把变了的格子画到“屏幕”上，屏幕要和网格处处一样
void test_sand_screen() {
    SandRun run;
    std::vector<uint8_t> screen(static_cast<size_t>(120) * 67, 0);
    int painted = 0;
    auto paint = [&screen, &painted](int index, uint8_t kind) { screen[static_cast<size_t>(index)] = kind; ++painted; };
    auto frame = [&] {
        run.one();
        painted = 0;
        const bool changed = run.field.reportChanges(paint);
        CHECK(changed == (painted != 0));
        CHECK(screen == run.field.cells);                   // 报告完，屏幕和网格一样
    };
    run.field.scatter(20261202u, 0.35f);
    for (size_t k = 0; k < run.field.cells.size(); ++k) screen[k] = run.field.cells[k];   // 进小程序：整屏画一遍
    painted = 0;
    run.field.reportChanges(paint);
    CHECK(painted == 0);                                    // 刚整屏画过：没有变化
    for (int i = 0; i < 30; ++i) frame();                    // 落下、落定
    run.turn(-0.97f, 0.0f);
    for (int i = 0; i < 30; ++i) frame();                    // 颠倒
    run.turn(0.97f, -0.03f);
    for (int i = 0; i < 40; ++i) frame();
    run.turn(0.0f, -0.90f);
    for (int i = 0; i < 110; ++i) frame();                   // 转向左、流完
    for (int i = 0; i < 8; ++i) { run.rx = 2.5f; run.ry = 0.3f; frame(); run.rx = -2.5f; run.ry = 0.3f; frame(); }   // 晃
    run.turn(0.97f, -0.03f);
    for (int i = 0; i < 120; ++i) frame();
    CHECK(run.settled());
    const int quiet = painted;
    frame();
    CHECK(painted == 0 && quiet == 0);
}

// 一块完全密实、两头都顶着边的沙，转 90° 之后也得流过去。
// 上面几组里沙是洒下来落的，面上有一层松散的沙，转过去的时候光靠“前面空了就起飞”也能流，
// 分不出“沙面上比休止角陡的地方要起飞”这一条有没有用。所以专门摆一块密实的
void test_sand_block() {
    SandRun run;
    for (int y = 44; y < 67; ++y)
        for (int x = 0; x < 120; ++x) CHECK(run.field.place(x, y, 1));
    const int n = 120 * 23;
    CHECK(static_cast<int>(run.field.grains.size()) == n);
    sandCheck(run, n);
    const double before = run.centroid().first;
    run.hold(10);
    CHECK(run.field.awake == 0 && run.centroid().first == before);      // 立着放着：不动

    run.turn(0.0f, -0.90f);                                // 重力向左
    const int frames = run.settle(600);
    CHECK(frames >= 0 && frames < 200);
    sandCheck(run, n);
    CHECK(run.centroid().first < 45);                      // 流到左边去了
}

// 飞着的沙一步能挪好几格（flySpeed）。前面第 1 格空着、第 2 格有停着的沙：它得停到第 1 格上，被第 2 格托住。
// 要是一步跳过去、被挡住就停在原地不动，它的前面还空着，下一步又被判成没托住、再起飞、再被挡住，原地打转，
// 永远停不下来（2026-12-03 的原型上出过：20 个种子里撞上一个）。1 到 4 格各查一遍
void test_sand_blocked_ahead() {
    for (int reach = 1; reach <= 4; ++reach) {
        SandRun run;
        auto& f = run.field;
        f.p.flySpeed = reach;
        f.p.minSpeed = 255;                            // 两粒都飞得最快：一步至少想挪 reach 格
        CHECK(f.place(60, 64, 1));                     // 要落下去的那一粒
        for (int x = 56; x <= 64; ++x) CHECK(f.place(x, 66, 1));   // 底下贴着屏幕底边的一小段平地（只有一粒的话，它会从那粒顶上滑走）
        f.launch(0, 0, 600);                           // 朝下抛出去。frame、restless 收的是重力沿屏幕 x、y 的分量：立着是 (-0.03, 0.97)
        int frames = 0;
        while (frames < 60 && !(f.flyingCount == 0 && f.awake == 0)) {
            f.frame(-0.03f, 0.97f, false);
            ++frames;
        }
        const sand::Grain& g = f.grains[0];
        if ((g.x >> 8) != 60 || (g.y >> 8) != 65 || frames >= 60)
            printf("  一步 %d 格：走了 %d 帧之后那一粒%s在 (%d, %d)\n", reach, frames, g.flying ? "还在空中，" : "停着，", g.x >> 8, g.y >> 8);
        CHECK(frames < 60);                            // 停得下来（原地打转的话到不了这一步）
        CHECK((g.x >> 8) == 60 && (g.y >> 8) == 65);   // 停在第 1 格上
        f.frame(-0.03f, 0.97f, false);
        CHECK(f.flyingCount == 0 && f.awake == 0);     // 被托住了，不再起飞
        CHECK(f.restless(-0.03f, 0.97f) == 0);
        sandCheck(run, 10);
    }
}

// 每一帧落地的沙粒数（给声音用的）：在空中飞的时候是 0，停下来的那一帧是 1，之后又是 0。平放时被就地按停的不算。
// 两种停下都要算：撞到屏幕边停在原来那一格；挪出去一格、被下一格挡住，停在前头走过的那一格
void test_sand_landed_count() {
    SandRun run;
    auto& f = run.field;
    f.p.steps = 1;
    f.p.minSpeed = 255;
    CHECK(f.place(60, 0, 1));
    f.launch(0, 0, 0);                                  // 从顶上掉下去
    int landedFrames = 0, steps = 0;
    while (steps < 100 && !(steps > 0 && f.grains[0].flying == 0)) {
        f.frame(-0.03f, 0.97f, false);
        ++steps;
        if (f.landedCount) {
            CHECK(f.landedCount == 1);
            ++landedFrames;
        }
    }
    CHECK(landedFrames == 1);
    CHECK(f.grains[0].flying == 0);
    f.frame(-0.03f, 0.97f, false);
    CHECK(f.landedCount == 0);                          // 停稳了就没有
    // 平放：在空中的沙被就地按停，不算落地
    CHECK(f.place(30, 10, 1));
    f.launch(1, 0, 0);
    f.frame(0.97f, 0.03f, false);                       // 重力横过来了：两粒都往右飞
    CHECK(f.grains[1].flying == 1);
    f.frame(0.02f, 0.02f, false);                       // 平放
    CHECK(f.grains[1].flying == 0);
    CHECK(f.landedCount == 0);
    sandCheck(run, 2);
    // 挪出去一格、被下一格挡住：一步挪 2 格，第 1 格空、第 2 格有沙，停在第 1 格上
    SandRun run2;
    auto& f2 = run2.field;
    f2.p.steps = 1;
    f2.p.minSpeed = 255;
    CHECK(f2.place(60, 64, 1));
    for (int x = 56; x <= 64; ++x) CHECK(f2.place(x, 66, 1));
    f2.launch(0, 0, 600);
    f2.frame(-0.03f, 0.97f, false);
    CHECK(f2.grains[0].flying == 0 && (f2.grains[0].y >> 8) == 65);
    CHECK(f2.landedCount == 1);
    f2.frame(-0.03f, 0.97f, false);
    CHECK(f2.landedCount == 0);
    sandCheck(run2, 10);
}

// 沙子的声音该多响：跟着每一帧落地的沙粒数走。没沙落地就不出声也不放；有落地就开始放；落地越多越响，到上限为止；
// 落地停了以后淡下去，过了半秒把这一路关掉；再有沙落地又放。帧长变了，淡下去用的时间差不多
void test_sand_sound_level() {
    sand::SoundLevel s;
    CHECK(!s.playing());
    CHECK(s.update(0, 30) == 0);
    CHECK(!s.playing());                                // 一直没动：不放、不响
    CHECK(s.update(40, 30) > 0);
    CHECK(s.playing());                                 // 有沙落地：开始放
    {
        sand::SoundLevel t;
        const int first = t.update(400, 30);            // 整层砸下去：头一帧就响到一半以上（起音 15 毫秒），不是慢吞吞地起来
        if (first * 10 < t.p.ceiling * 5) printf("  整层砸下去头一帧的音量 %d，上限 %d\n", first, t.p.ceiling);
        CHECK(first * 10 >= t.p.ceiling * 5);
    }
    // 落地越多越响，一直到 full 为止。持续同一个落地数走上几十帧之后的稳态音量
    auto steady = [](int landed) { sand::SoundLevel t; int v = 0; for (int i = 0; i < 60; ++i) v = t.update(landed, 30); return v; };
    int last = 0;
    bool rising = true;
    for (int landed : {5, 20, 60, 120, 400}) {
        const int v = steady(landed);
        if (v <= last) rising = false;
        last = v;
    }
    CHECK(rising);
    CHECK(steady(5000) == last);                        // 比 full 还多：不再涨
    // 动得多少要听得出差别：洒下来一屏的时候一帧中位 190 粒落地，响到一半上下；猛砸、猛流才到头；只剩三两粒在滚，很轻
    const int mid = steady(190);
    if (mid * 10 < last * 4 || mid * 10 > last * 6) printf("  一帧 190 粒落地：音量 %d，最响 %d\n", mid, last);
    CHECK(mid * 10 >= last * 4 && mid * 10 <= last * 6);
    CHECK(steady(430) == last);                         // 一帧 430 粒：到头
    CHECK(steady(3) <= last * 2 / 100);
    sand::SoundLevel full;
    int v = 0;
    for (int i = 0; i < 40; ++i) v = full.update(400, 30);
    CHECK(v == full.p.ceiling);                         // 到上限就不再涨
    CHECK(full.update(100000, 30) == full.p.ceiling);
    // 落地停了：一帧比一帧小，淡到 0，再过半秒 playing 变成假
    sand::SoundLevel f;
    for (int i = 0; i < 40; ++i) f.update(400, 30);
    int prev = f.update(0, 30);
    CHECK(prev > 0 && prev < f.p.ceiling);
    int frames = 0;
    while (f.playing() && frames < 200) {
        const int now = f.update(0, 30);
        CHECK(now <= prev);
        prev = now;
        ++frames;
    }
    if (frames < 30 || frames > 55) printf("  声音淡到关掉用了 %d 帧（30 毫秒一帧）\n", frames);
    CHECK(!f.playing());
    CHECK(prev == 0);
    CHECK(frames >= 30 && frames <= 55);                // 淡出 150 毫秒的时间常数，加上 500 毫秒：30 毫秒一帧是 40 多帧
    // 帧长变成 60 毫秒：用的帧数少一半，时间差不多
    sand::SoundLevel g;
    for (int i = 0; i < 20; ++i) g.update(400, 60);
    int gframes = 0;
    while (g.playing() && gframes < 200) {
        g.update(0, 60);
        ++gframes;
    }
    if (gframes < 15 || frames < gframes * 15 / 10) printf("  60 毫秒一帧：声音淡到关掉用了 %d 帧，30 毫秒一帧是 %d 帧\n", gframes, frames);
    CHECK(gframes >= 15);                               // 60 毫秒一帧是 20 多帧
    CHECK(frames >= gframes * 15 / 10);                 // 不到 30 毫秒一帧的三分之二
    // 关掉之后又有沙落地：重新放；再淡下去，还是要过半秒才关（不是一没声就关）
    CHECK(f.update(50, 30) > 0 && f.playing());
    for (int i = 0; i < 40; ++i) f.update(400, 30);
    f.update(0, 30);
    int again = 0;
    while (f.playing() && again < 200) {
        f.update(0, 30);
        ++again;
    }
    if (again != frames) printf("  第二次淡到关掉用了 %d 帧，第一次是 %d 帧\n", again, frames);
    CHECK(again == frames);
    CHECK(full.playing() && full.level() > 0.9f);
    full.reset();                                      // 归零：正响着的时候归零，要马上不放、不响
    CHECK(!full.playing() && full.level() == 0.0f && full.update(0, 30) == 0);
}

// 一步挪 2 到 4 格，掉下来得明显快：进小程序洒下来那一屏，落稳用的帧数大致按倍数缩。
// 12-03 在 Mac 上量的（20 个种子）：1 格 42 帧，2 格 22，3 格 15，4 格 12。
// 这里只卡「快了多少」的下限，不卡具体几帧（和种子有关）：N 格用的帧数要少于 1 格的 (1/N + 0.25) 倍。
// 另查每粒沙的最快速度、受的重力确实按倍数放大：一粒飞得最快的沙在空中走到匀速之后，6 步走 6×N 格
void test_sand_fall_speed() {
    int base = 0;
    for (int reach = 1; reach <= 4; ++reach) {
        {
            SandRun run;
            auto& f = run.field;
            f.p.flySpeed = reach;
            f.p.minSpeed = 255;
            f.p.minGravity = 154;
            f.p.steps = 1;
            CHECK(f.place(60, 0, 1));
            f.launch(0, 0, 0);
            for (int i = 0; i < 10; ++i) f.frame(-0.03f, 0.97f, false);      // 先走 10 步，等到匀速
            const int y0 = f.grains[0].y >> 8;
            for (int i = 0; i < 6; ++i) f.frame(-0.03f, 0.97f, false);
            const int dy = (f.grains[0].y >> 8) - y0;
            if (dy < 6 * reach - 2 || dy > 6 * reach) printf("  一步 %d 格：匀速之后 6 步走了 %d 格，应当是 %d 格上下\n", reach, dy, 6 * reach);
            CHECK(dy >= 6 * reach - 2 && dy <= 6 * reach);
        }
        SandRun run;
        run.field.p.flySpeed = reach;
        run.field.scatter(20261203u, 0.35f);
        const int n = static_cast<int>(run.field.grains.size());
        const int frames = run.settle(400);
        if (frames < 0) printf("  一步 %d 格：400 帧了还没落稳\n", reach);
        CHECK(frames >= 0);
        sandCheck(run, n);
        if (reach == 1) {
            base = frames;
            continue;
        }
        const int limit = static_cast<int>(base * (1.0 / reach + 0.25));
        if (frames >= limit) printf("  一步 %d 格：落稳用了 %d 帧，1 格是 %d 帧，应当不到 %d 帧\n", reach, frames, base, limit);
        CHECK(frames < limit);
    }
}

// 一步里每粒沙最多挪 flySpeed 格（一直在空中飞着的；停下来时让开到旁边不算）。它是沿着路一小段一小段挪的，
// 每一小段最多 1 格；那一小段一小段走得对不对，test_sand_blocked_ahead 和乱折腾那组盯着
void test_sand_one_cell() {
    for (int reach = 1; reach <= 4; ++reach) {
        SandRun run;
        run.field.p.steps = 1;                                 // 一次看一步
        run.field.p.flySpeed = reach;
        run.field.scatter(20261202u, 0.35f);
        const int n = static_cast<int>(run.field.grains.size());
        // 停下来的时候会让开：跳到后面一格、侧面的空格上去。那是挑好了的空格，不会压到别的沙，所以不算，只查一直在空中飞的
        std::vector<int> px(static_cast<size_t>(n)), py(static_cast<size_t>(n));
        std::vector<uint8_t> wasFlying(static_cast<size_t>(n), 0);
        auto remember = [&] { for (int i = 0; i < n; ++i) { const sand::Grain& g = run.field.grains[static_cast<size_t>(i)]; px[static_cast<size_t>(i)] = g.x >> 8; py[static_cast<size_t>(i)] = g.y >> 8; wasFlying[static_cast<size_t>(i)] = g.flying; } };
        remember();
        int hops[3] = {0, 0, 0};
        for (int i = 0; i < 150; ++i) {                        // 落下、落定
            run.one();
            for (int k = 0; k < n; ++k) {
                const sand::Grain& g = run.field.grains[static_cast<size_t>(k)];
                const int dx = std::abs((g.x >> 8) - px[static_cast<size_t>(k)]), dy = std::abs((g.y >> 8) - py[static_cast<size_t>(k)]);
                if (!wasFlying[static_cast<size_t>(k)] || !g.flying) continue;
                if (dx > reach || dy > reach) { printf("  一步 %d 格：沙 %d 在空中一步从 (%d, %d) 挪到 (%d, %d)\n", reach, k, px[static_cast<size_t>(k)], py[static_cast<size_t>(k)], g.x >> 8, g.y >> 8); CHECK(false); return; }
                ++hops[(dx > 0) + (dy > 0)];
            }
            remember();
        }
        CHECK(hops[1] > 0);                                    // 直着走的
        CHECK(hops[2] > 0);                                    // 斜着走的
    }
}

// 起飞的时候不带初速度、也不等：刚起飞的那一步谁都没挪格子，可不能因此就以为都停了、不再往下算
void test_sand_no_push() {
    SandRun run;
    run.field.p.startSpeed = 0;
    run.field.p.startDelay = 0;
    run.field.scatter(20261202u, 0.35f);
    const int frames = run.settle(400);
    CHECK(frames >= 0 && frames < 80);
    CHECK(run.field.flyingCount == 0 && run.field.awake == 0);
    sandCheck(run, static_cast<int>(run.field.grains.size()));
    CHECK(run.centroid().second > 67 * 0.6);
}

// 沙很密的时候晃几下：落下来的时候到处是两粒挤进同一格、要往旁边让的。让不开的那粒得找得到别的空格停下来
// （沙是三成五的时候很少碰上，六成的时候一晃就有）
void test_sand_dense() {
    SandRun run;
    run.field.scatter(20261202u, 0.6f);
    const int n = static_cast<int>(run.field.grains.size());
    CHECK(run.settle(400) >= 0);
    for (int round = 0; round < 4; ++round) {
        for (int i = 0; i < 4; ++i) {
            run.rx = i % 2 ? 2.5f : -2.5f;
            run.ry = 0.3f;
            run.one();
        }
        run.turn(0.97f, -0.03f);
        const int frames = run.settle(1500);
        if (frames < 0) printf("  第 %d 回：晃完停不稳（在空中 %d）\n", round, run.field.flyingCount);
        CHECK(frames >= 0);
        sandCheck(run, n);
    }
}

// 重力朝左或者朝右、沙都停稳了之后，每一列问一遍「离 33 最近的空格」，和一格一格数出来的比。
// tieBig：一样近的时候是不是该取位置大的
void checkNearest(SandRun& run, bool tieBig) {
    auto& f = run.field;
    for (int line = 0; line < 120; ++line) {
        const int k = f.nearestFreeOn(line, 33);
        int nearest = 999, best = -1;                       // 一格一格数出来的答案：有没有空格，离 33 最近的空格在哪
        for (int y = 0; y < 67; ++y)
            if (f.isEmpty(line, y) && std::abs(y - 33) <= nearest) { nearest = std::abs(y - 33); best = y; }
        if (!tieBig) {                                      // 取位置小的：一样近的时候不能让后面的盖掉前面的
            best = -1;
            nearest = 999;
            for (int y = 66; y >= 0; --y)
                if (f.isEmpty(line, y) && std::abs(y - 33) <= nearest) { nearest = std::abs(y - 33); best = y; }
        }
        CHECK(f.lineHasRoom(line) == (best >= 0));
        CHECK(k == best);
    }
}

// 换线找空格子的时候，「离自己最近的空格」得真是最近的：位置小的、位置大的、一样近、贴着两头、线上全满、
// 跨 32 格的那个字边界。平时几乎用不上这一步，可它是兜底，错了就是沙被搬错地方。
// 一样近的时候取哪一头是 12-02 定下来的，跟着重力走（见 core/sand.h 的 bigFirst）：重力朝下、朝左取位置大的，
// 朝上、朝右取位置小的
void test_sand_nearest() {
    SandRun run;
    auto& f = run.field;
    CHECK(f.nearestFreeOn(10, 50) == 50);                  // 空屏：就是自己这个位置
    CHECK(f.lineHasRoom(10));
    // 第 10 行只留 x=31、x=32 和 x=80 三个空格；位图 32 位一个字，32 和 80 各是一个字的头一个
    for (int x = 0; x < 120; ++x)
        if (x != 31 && x != 32 && x != 80) CHECK(f.place(x, 10, 1));
    CHECK(f.lineHasRoom(10));
    CHECK(f.nearestFreeOn(10, 50) == 32);                  // 离 32 近
    CHECK(f.nearestFreeOn(10, 40) == 32);
    CHECK(f.nearestFreeOn(10, 60) == 80);
    CHECK(f.nearestFreeOn(10, 56) == 80);                  // 一样近：重力朝下，取位置大的
    CHECK(f.nearestFreeOn(10, 31) == 31);                  // 空格就在自己这个位置上
    CHECK(f.nearestFreeOn(10, 32) == 32);
    CHECK(f.nearestFreeOn(10, 80) == 80);
    CHECK(f.nearestFreeOn(10, 30) == 31);
    CHECK(f.nearestFreeOn(10, 33) == 32);
    CHECK(f.nearestFreeOn(10, 0) == 31);                   // 贴着两头
    CHECK(f.nearestFreeOn(10, 119) == 80);
    // 第 10 行只剩 x=32 一个空格：找的范围要跨过字的边界（32 是第二个字的头一位），从哪一头找都得找得到
    CHECK(f.place(80, 10, 1));
    CHECK(f.place(31, 10, 1));
    for (int x = 0; x < 120; ++x) CHECK(f.nearestFreeOn(10, x) == 32);
    CHECK(f.place(32, 10, 1));                             // 第 10 行填满了
    CHECK(!f.lineHasRoom(10));
    CHECK(f.nearestFreeOn(10, 60) == -1);
    CHECK(f.lineHasRoom(11));                              // 没放过沙的行，整行都是空格
    // 再把第 11 行只留 x=64 一个空格，第 10 行已经全满：一格一格对位图，不能把两行记串了
    for (int x = 0; x < 120; ++x)
        if (x != 64) CHECK(f.place(x, 11, 1));
    for (int x = 0; x < 120; ++x) CHECK(f.nearestFreeOn(11, x) == 64);
    CHECK(f.lineErrors() == 0);
    // 让沙动起来之后再问（位图跟着起飞、停下改）：朝左，沙会塌到左边
    const int n = static_cast<int>(f.grains.size());
    run.turn(0.0f, -0.90f);
    run.settle(400);
    sandCheck(run, n);
    CHECK(f.lineErrors() == 0);
    // 现在线是列。每一列要么全满（没有空格），要么能找到的空格真是空的、而且离 33 最近（一样近取位置大的：重力朝左）
    checkNearest(run, true);
    run.turn(0.0f, 0.90f);                                  // 再转到重力朝右：一样近取位置小的
    run.settle(1500);
    sandCheck(run, n);
    CHECK(f.lineErrors() == 0);
    checkNearest(run, false);
    CHECK(f.nearestFreeOn(-1, 10) == -1);
    CHECK(f.nearestFreeOn(120, 10) == -1);
}

// 找格子的先后，四个方向各查一遍。画面是按这个先后验证过的（12-02），先后错了沙就让错了地方。
// 2026-12-03 出过：把「先看背离重力的线」写成了按行号、列号排，重力朝左的时候反过来，成了先往重力那一头让；
// 还给第 2 步加过一个「自己这条线上没有空格就跳过」的捷径，可第 2 步是横穿着这些线走的，两者没关系。
// 这两处已有的测试都看不出来（它们不分方向），是一格一格摆出来问「会让到哪去」才查出来的。
// 摆法：一屏沙几乎全满，只留几个空格，问停在正中间那格的沙会让到哪去。
// 「往后几格、往侧面几格」是照着重力说的：往后是背离重力，侧面是垂直于重力
void test_sand_yield_order() {
    struct Dir { float gx, gy; int fx, fy; const char* name; };
    const Dir dirs[] = {{0.0f, 0.97f, 0, 1, "下"}, {0.0f, -0.97f, 0, -1, "上"}, {0.97f, 0.0f, 1, 0, "右"}, {-0.97f, 0.0f, -1, 0, "左"}};
    for (const Dir& d : dirs) {
        const int sx = -d.fy, sy = d.fx;                    // 侧面的方向
        const int px = 60, py = 33;                         // 这粒沙停在哪
        auto at = [&](int back, int side) {                 // 往后 back 格、往侧面 side 格是哪一格
            return std::pair<int, int>{px - back * d.fx + side * sx, py - back * d.fy + side * sy};
        };
        // 摆一屏沙：free 里的格子留空，别的全放上（包括它自己这一格：它挤在别人的格子里）。返回让到的那一格
        auto ask = [&](const std::vector<std::pair<int, int>>& free, std::pair<int, int>& got) {
            sand::Field<> f{120, 67};
            for (int y = 0; y < 67; ++y)
                for (int x = 0; x < 120; ++x) {
                    bool keep = false;
                    for (const auto& c : free) keep = keep || (c.first == x && c.second == y);
                    if (!keep) CHECK(f.place(x, y, 1));
                }
            CHECK(static_cast<int>(f.grains.size()) + static_cast<int>(free.size()) == 120 * 67);
            CHECK(f.lineErrors() == 0);
            int cx = -1, cy = -1;
            const bool found = f.landingSpot(d.gx, d.gy, px, py, cx, cy);
            got = {cx, cy};
            CHECK(f.registered() == 120 * 67 - static_cast<int>(free.size()));   // 只查不挪
            return found;
        };
        std::pair<int, int> got;
        auto expect = [&](const char* what, int back, int side) {
            const auto want = at(back, side);
            if (got != want) printf("  重力朝%s：%s，让到了 (%d, %d)，应该是往后 %d 格、往侧面 %d 格的 (%d, %d)\n", d.name, what, got.first, got.second, back, side, want.first, want.second);
            CHECK(got == want);
        };
        // 1. 近处的窗口最优先：窗口里有格子，就不往远处去
        CHECK(ask({at(1, 0), at(5, 0), at(12, 6), at(13, 0), at(-1, 0)}, got));
        expect("窗口里最近的", 1, 0);
        CHECK(ask({at(1, 1), at(2, 0), at(2, 1)}, got));   // 窗口是三角形的（侧面最多和往后一样多）：往后 1 格、侧面 1 格，排在往后 2 格前面
        expect("窗口里先看往后近的", 1, 1);
        CHECK(ask({at(2, 1), at(2, 2)}, got));             // 往后一样多，先看侧面近的
        expect("窗口里往后一样多先看侧面近的", 2, 1);
        // 2. 窗口里没有：直着往后，从第 13 格起，第一个空格。别的方向再有近的空格也不去
        CHECK(ask({at(13, 0), at(20, 5), at(0, 25), at(-1, 1), at(14, 0)}, got));
        expect("直着往后", 13, 0);
        CHECK(ask({at(25, 0), at(20, 0)}, got));
        expect("直着往后找到哪算哪", 20, 0);
        // 自己这条线全满，也不能跳过直着往后那一步：它横穿着线走，和自己这条线有没有空格没关系
        // （12-03 加过这么一个「自己这条线没有空格就跳过」的捷径，新旧对比才查出来）
        CHECK(ask({at(13, 0), at(1, 30)}, got));
        expect("自己这条线全满也先直着往后", 13, 0);
        CHECK(ask({at(0, 2), at(-1, 0), at(-2, 0)}, got)); // 直着往后全满：朝着重力那边的线再近也不先看，先看自己这条线
        expect("自己这条线上近的", 0, 2);
        // 3. 自己这条线上离自己最近的空格；一样近的时候取哪一头跟着方向走
        CHECK(ask({at(0, 5), at(0, -5)}, got));
        expect("一样近先看侧面负的那头", 0, -5);            // 换成位置说：重力朝下、朝左取位置大的，朝上、朝右取位置小的
        CHECK(ask({at(0, 5), at(0, -2)}, got));             // 不一样近就是近的
        expect("近的", 0, -2);
        // 4. 自己这条线全满：先看背离重力的线（往后几条），由近到远；
        //    哪怕朝着重力的线紧挨着自己（往前一条）、空格就在正旁边，也不先看
        CHECK(ask({at(-1, 0), at(3, 30)}, got));
        expect("先看背离重力的线", 3, 30);
        CHECK(ask({at(-1, 30), at(1, 30), at(2, 30)}, got));
        expect("背离重力的线由近到远", 1, 30);
        CHECK(ask({at(1, 30), at(2, 10)}, got));            // 两个都在窗口外面（侧面比往后多）。近的那条线上再远，也先看它
        expect("背离重力的线上离得远也先看", 1, 30);
        // 5. 背离重力的线全满，才看朝着重力的线，也是由近到远
        CHECK(ask({at(-2, 0), at(-1, 30)}, got));
        expect("再看朝着重力的线", -1, 30);
        CHECK(!ask({}, got));                                // 一格空格都没有：找不着
    }
}

// 晃得再凶，找空格子也不能一格一格地把整个屏幕翻一遍。2026-12-03 真机上用户晃设备，有一帧卡了 6.6 秒：
// 沙被甩到屏幕边上挤成全满的一条，挤进同一格的沙想停下时，每一粒都把整个屏幕扫一遍，一步里几千粒各扫几千格
// （Mac 上最忙的一帧 926 万格）。现在每条线存一个位图（哪些格子空着），停满的线一眼跳过，有空格的线用位运算
// 直接找到离自己最近的空格，找格子的先后一点没变。
// shakeWorst 按一种晃法晃 20 秒，返回找空格子最忙的一帧看了多少格；顺带每 50 帧查一遍沙屏自洽和位图。
// 它的读数在 SandRun 的 rx、ry 上跳，每帧都换成新的（±2.5g），是照着晃得很凶的情形造的
int runSpeed() { return sand::Params().flySpeed; }       // 默认一步挪几格
long shakeWorst(int mode, int reach, const char** modes) {
    SandRun run;
    run.field.p.flySpeed = reach;
    run.field.scatter(20261203u, 0.35f);
    const int n = static_cast<int>(run.field.grains.size());
    CHECK(run.settle(400) >= 0);
    uint32_t r = 777;
    long worst = 0;
    int worstFrame = -1;
    for (int i = 0; i < 600; ++i) {
        switch (mode) {
            case 0: run.rx = i % 2 ? 2.5f : -2.5f; run.ry = 0.3f; break;
            case 1: run.rx = (i / 4) % 2 ? 2.5f : -2.5f; run.ry = (i / 4) % 2 ? 0.3f : -0.3f; break;
            case 2:
                r ^= r << 13; r ^= r >> 17; r ^= r << 5; run.rx = static_cast<float>(static_cast<int>(r % 5001) - 2500) / 1000.0f;
                r ^= r << 13; r ^= r >> 17; r ^= r << 5; run.ry = static_cast<float>(static_cast<int>(r % 5001) - 2500) / 1000.0f;
                break;
            case 3: run.rx = 2.0f * std::cos(i * 0.25f); run.ry = 2.0f * std::sin(i * 0.25f); break;
            case 4: run.rx = (i / 10) % 2 ? 2.5f : -2.5f; run.ry = 0.0f; break;
            default: run.rx = 2.0f * std::cos(i * 0.6f); run.ry = 2.0f * std::sin(i * 0.6f); break;
        }
        const long before = run.field.landLooks;
        run.one();
        const long looks = run.field.landLooks - before;
        if (looks > worst) { worst = looks; worstFrame = i; }
        if (i % 50 == 0) sandCheck(run, n);
    }
    if (worst >= 300000) printf("  「%s」一步 %d 格，第 %d 帧找空格子看了 %ld 格\n", modes[mode], reach, worstFrame, worst);
    sandCheck(run, n);
    run.turn(0.97f, -0.03f);
    CHECK(run.settle(1500) >= 0);                  // 晃完还是能停稳
    sandCheck(run, n);
    return worst;
}

// 六种晃法按默认的速度（现在一步 2 格）各晃一遍，每帧看的格子数不超过 30 万。门槛防的是换回整屏扫描那种
// 926 万格的退步。飞着的沙一步挪几格，每帧落地的沙就多密，找空格子的量跟着涨：拿最忙的两种晃法在 1、3、4 格上
// 也各量一遍，一样不能超过 30 万（12-03 在 Mac 上量的：1 格 13.9 万，2 格 20.5 万，3 格 25.7 万，4 格 24.8 万）
void test_sand_shake_cost() {
    const char* modes[] = {"每帧左右换边", "每 4 帧换边", "每帧随机方向", "绕圈", "每 10 帧上下翻", "快绕圈"};
    const int reach = runSpeed();                           // 默认的速度
    for (int mode = 0; mode < 6; ++mode) {
        const long worst = shakeWorst(mode, reach, modes);
        printf("  「%s」最忙的一帧找空格子看了 %ld 格\n", modes[mode], worst);
        CHECK(worst < 300000);
    }
    for (int other : {1, 3, 4})
        for (int mode : {0, 2}) CHECK(shakeWorst(mode, other, modes) < 300000);
}

// 乱折腾：随机地转、晃、平放，每一下的快慢也随机。每一帧都查“能动的停着的沙都在名单上”，最后立着放好要能停稳。
// 上面几组是照着想到的情形摆的，这一组专管没想到的：2026-12-02 头一回跑就找出一处方向判断前后不一致
// （判断换没换方向用的是浮点数，走一步用的是取整以后的数，45 度附近两边说得不一样），
// 还找出一粒沙挤进别人的格子之后永远停不下来。固定种子，每次跑的一样。
// 32 个场景：前 24 个沙是三成半，后 8 个是六成；一步挪 1 到 4 格轮着来（scene % 4 + 1），两种沙量下四种都走到
void test_sand_chaos() {
    uint32_t random = 12345u;
    auto next = [&random] {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        return random;
    };
    for (int scene = 0; scene < 32; ++scene) {
        SandRun run;
        run.field.p.flySpeed = scene % 4 + 1;
        run.field.scatter(next(), scene < 24 ? 0.35f : 0.6f);   // 后 8 个场景沙放到六成：挤在一格里的沙多，让位置的情形多
        const int n = static_cast<int>(run.field.grains.size());
        int since = 0, turnFrames = 0, turnLeft = 0;
        float fromX = run.rx, fromY = run.ry, toX = run.rx, toY = run.ry;
        for (int i = 0; i < 300; ++i) {
            if (turnLeft > 0) {                    // 正在转过去：先慢后快再慢
                const float t = (std::cos(3.14159265f * (1.0f - static_cast<float>(turnFrames - turnLeft + 1) / turnFrames)) + 1.0f) * 0.5f;
                run.rx = fromX + (toX - fromX) * t;
                run.ry = fromY + (toY - fromY) * t;
                --turnLeft;
            } else if (++since > 25 + static_cast<int>(next() % 30)) {
                since = 0;
                const uint32_t what = next() % 10;
                if (what < 5) {                     // 换个姿势：屏面里的重力朝随便哪个方向，0.8 到 1.0g
                    const float angle = static_cast<float>(next() % 6283) / 1000.0f, mag = 0.8f + static_cast<float>(next() % 200) / 1000.0f;
                    toX = mag * std::cos(angle);
                    toY = mag * std::sin(angle);
                    fromX = run.rx;
                    fromY = run.ry;
                    turnFrames = turnLeft = 1 + static_cast<int>(next() % 20);   // 1 帧是猛地一下，20 帧是慢慢地转
                } else if (what < 7) {              // 晃：读数猛地跳
                    run.rx = static_cast<float>(static_cast<int>(next() % 5001) - 2500) / 1000.0f;
                    run.ry = static_cast<float>(static_cast<int>(next() % 2001) - 1000) / 1000.0f;
                } else if (what < 8) {              // 平放
                    run.rx = 0.03f;
                    run.ry = -0.02f;
                    turnFrames = turnLeft = 0;
                } else {                            // 立着
                    run.rx = 0.97f;
                    run.ry = -0.03f;
                    turnFrames = turnLeft = 0;
                }
            }
            run.one();                              // 里面的检查：不是平放的时候，能动的停着的沙都得在名单上
            sandCheck(run, n);
        }
        // 最后立着放好，要能停稳
        run.turn(0.97f, -0.03f);
        const int frames = run.settle(1500);
        if (frames < 0) printf("  第 %d 个场景：立着放好之后停不稳（在空中 %d，能动 %d）\n", scene, run.field.flyingCount, run.field.restless(run.tilt.gx, run.tilt.gy));
        CHECK(frames >= 0);
        sandCheck(run, n);
    }
}

// 读数换成重力，以及是不是被甩了
void test_sand_tilt() {
    sand::Tilt t;
    t.update(0.97f, -0.03f);                    // 立着（屏幕朝上），Task 5 实测的读数
    CHECK(!t.kick);
    CHECK(std::fabs(t.gx) < 0.05f && std::fabs(t.gy - 0.97f) < 0.01f);     // 第一次读数直接用
    for (int i = 0; i < 20; ++i) t.update(0.97f, -0.03f);
    CHECK(std::fabs(t.gx + 0.03f) < 0.01f && std::fabs(t.gy - 0.97f) < 0.01f);

    for (int i = 0; i < 20; ++i) t.update(-0.08f, 0.90f);       // 转成重力朝右
    CHECK(!t.kick);
    CHECK(std::fabs(t.gx - 0.90f) < 0.01f && std::fabs(t.gy + 0.08f) < 0.01f);
    for (int i = 0; i < 20; ++i) t.update(0.0f, -0.90f);        // 朝左
    CHECK(std::fabs(t.gx + 0.90f) < 0.01f && std::fabs(t.gy) < 0.01f);
    for (int i = 0; i < 20; ++i) t.update(-0.97f, 0.0f);        // 朝上
    CHECK(std::fabs(t.gx) < 0.01f && std::fabs(t.gy + 0.97f) < 0.01f);
    t.update(0.30f, 0.0f);                                       // 读数跳了 0.3g 以上：甩了一下
    CHECK(t.kick);
    for (int i = 0; i < 6; ++i) {
        t.update(i % 2 ? 0.30f : 0.95f, 0.0f);                  // 接着来回跳，每次都跳 0.65g
        CHECK(!t.kick);                                         // 刚甩过，六帧之内不再算
    }
    t.update(0.95f, 0.0f);
    CHECK(t.kick);                                              // 六帧过了：重新算
    for (int i = 0; i < 20; ++i) t.update(0.95f, 0.0f);
    CHECK(!t.kick);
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
    test_sand_fall();
    test_sand_turn();
    test_sand_still();
    test_sand_kick();
    test_sand_block();
    test_sand_one_cell();
    test_sand_blocked_ahead();
    test_sand_landed_count();
    test_sand_sound_level();
    test_sand_fall_speed();
    test_sand_no_push();
    test_sand_screen();
    test_sand_dense();
    test_sand_nearest();
    test_sand_yield_order();
    test_sand_shake_cost();
    test_sand_chaos();
    test_sand_tilt();
    test_sand_wav();
    test_lineframer();
    test_bitmap_find();
    test_bitmap_glyph();
    test_bitmap_draw();
    printf(fails ? "有 %d 项失败\n" : "全部通过（0 项失败）\n", fails);
    return fails ? 1 : 0;
}
