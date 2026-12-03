#!/usr/bin/env python3
# 沙子的变异测试：把实现故意改坏几十处，每一处都编译、跑一遍主机测试，看测试报不报。
# 改的是 core/sand.h；写成 ("sand_sound.h", 改坏函数) 的改 core/sand_sound.h。
#
#   用法：python3 firmware/test/mutate_sand.py [只跑名字带这个词的]
#
# 主机测试全过只说明「写进测试的情形都对了」。这里查的是反过来：实现坏了，测试发不发现。
# 没报的那几处要逐个弄清为什么——是行为本来就没变（可以不管），还是测试有漏洞（要补）。
# 「改坏脚本出错」是下面的锚点和 sand.h 里的文字对不上了（代码改过了），把锚点更新一下再用
#
# 每处都要编译一遍、跑一遍主机测试。各处互不相干，是同时跑的，全跑一遍几分钟。
# 只跑几处：python3 firmware/test/mutate_sand.py wake
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ProcessPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
SRC = os.path.join(ROOT, "firmware", "zz_stick", "src")
src_path = os.path.join(SRC, "core", "sand.h")
work = os.path.join(tempfile.gettempdir(), "zz-sand-mutants")


def sub(old, new):
    """返回一个函数：把 old 换成 new（必须恰好出现一次）"""
    def apply(s):
        assert s.count(old) == 1, "锚点出现 %d 次：%r" % (s.count(old), old[:50])
        return s.replace(old, new)
    return apply


def cut(a, b):
    """返回一个函数：把从 a 到 b（不含）之间的内容删掉"""
    def apply(s):
        assert s.count(a) == 1 and s.count(b) == 1, "锚点：a %d 次，b %d 次" % (s.count(a), s.count(b))
        return s[:s.index(a)] + s[s.index(b):]
    return apply


MUTANTS = {
    # ---- 叫醒 ----
    "nowake": sub("        flag(cx - fx, cy - fy);\n        for (int k = 1; k <= p.rest; ++k) {", "        for (int k = 1; k <= p.rest; ++k) {"),
    "noslidenotice": sub("        owner[cell(px, py)] = 0;\n        setFree(px, py);\n        g.flying = 1;\n        aloft.push_back(static_cast<uint16_t>(index + 1));\n        wake(px, py);\n",
                        "        owner[cell(px, py)] = 0;\n        setFree(px, py);\n        g.flying = 1;\n        aloft.push_back(static_cast<uint16_t>(index + 1));\n"),
    "nosides": cut("        for (int k = 1; k <= p.rest; ++k) {\n            flag(cx + k * sx, cy + k * sy);", "    }\n    SAND_INLINE void flag("),
    "wrongside": sub("            flag(cx - fx + k * sx, cy - fy + k * sy);\n            flag(cx - fx - k * sx, cy - fy - k * sy);\n",
                     "            flag(cx + fx + k * sx, cy + fy + k * sy);\n            flag(cx + fx - k * sx, cy + fy - k * sy);\n"),
    "noself": lambda s: sub("        if (land(g, index, cpx, cpy)) {\n            g.dirty = 1;\n            ++landedCount;\n            wakeList.push_back(static_cast<uint16_t>(index + 1));\n",
                            "        if (land(g, index, cpx, cpy)) {\n            ++landedCount;\n")(
        sub("                // 刚停下的沙自己进名单：停下的地方前面要是空的，下一步还得掉。\n                // 挨着它的不用叫醒：多了一粒停着的沙，只会让别的沙更不能动，不会让哪粒能动\n                g.dirty = 1;\n                wakeList.push_back(static_cast<uint16_t>(index + 1));\n",
            "")(s)),
    "dupflag": sub("        if (g.dirty) return;                          // 已经在名单上了\n", ""),
    "keepdirty": sub("        g.dirty = 0;\n        const int px = g.x >> 8, py = g.y >> 8;\n        if (!inside(px + fx, py + fy)) return;",
                     "        const int px = g.x >> 8, py = g.y >> 8;\n        if (!inside(px + fx, py + fy)) return;"),
    "flatwake": cut("        // 平放着沙不动：谁也不用重新看\n", "        awake = 0;\n        flyingCount = static_cast<int>(aloft.size());\n    }\n\n    // 把所有沙抛到空中"),
    "kickdirty": sub("            g.flying = 1;\n            g.dirty = 0;\n            g.delay = 0;\n", "            g.flying = 1;\n            g.delay = 0;\n"),
    # ---- 名单、方向 ----
    "dirfloat": sub("            const Gravity g = measureGravity(gx, gy, p.accel);\n            const int direction = g.fx == 0 ? (g.fy > 0 ? 1 : 2) : (g.fx > 0 ? 3 : 4);",
                     "            const int direction = std::fabs(gy) >= std::fabs(gx) ? (gy > 0 ? 1 : 2) : (gx > 0 ? 3 : 4);"),
    "nodir": sub("            if (direction != direction_) {", "            if (false) {"),
    "nocheckall": sub("        if (checkAll) {                                   // 方向换了、刚铺好沙：停着的沙全进名单",
                      "        if (false) {                                   // 方向换了、刚铺好沙：停着的沙全进名单"),
    "nonew": cut("        // 走的过程中叫醒的，这一步也看（名单会在走的过程中变长）\n", "        wakeList.clear();\n\n        // 在空中的沙，挪"),
    "nosort": sub("            order.resize(wakeList.size());\n            for (uint16_t i : wakeList) {\n                const Grain& g = grains[i - 1];\n                order[bucket[static_cast<size_t>(fx * (g.x >> 8) + fy * (g.y >> 8) + keyOffset)]++] = i;\n            }\n            wakeList.clear();                         // 接下来新叫醒的排在后面\n            for (uint16_t i : order) {\n                Grain& g = grains[i - 1];\n                if (g.dirty) check(g, static_cast<uint16_t>(i - 1), moved);\n            }\n        }\n",
                  "            order = wakeList;\n            wakeList.clear();\n            for (uint16_t i : order) {\n                Grain& g = grains[i - 1];\n                if (g.dirty) check(g, static_cast<uint16_t>(i - 1), moved);\n            }\n        }\n"),
    "sortback": sub("            for (int k = 2 * keyOffset; k >= 0; --k) {\n                const int c = bucket[static_cast<size_t>(k)];\n                bucket[static_cast<size_t>(k)] = static_cast<uint16_t>(place);",
                    "            for (int k = 0; k <= 2 * keyOffset; ++k) {\n                const int c = bucket[static_cast<size_t>(k)];\n                bucket[static_cast<size_t>(k)] = static_cast<uint16_t>(place);"),
    "stuckcheck": sub("        if (wakeList.empty() && settled()) return;", "        if (wakeList.empty() && awake == 0) return;"),
    "flynow": sub("        const size_t aloftEnd = aloft.size();\n", "        const size_t aloftEnd = 0;\n"),
    # ---- 物理本身 ----
    "noslide": sub("            const int s = t ? -first : first;\n            if (!sideOpen(px, py, s, sx, sy, fx, fy)) continue;",
                   "            const int s = t ? -first : first;\n            if (!sideOpen(px, py, s, sx, sy, fx, fy)) continue;\n            return false;"),
    "nojump": sub("            g.x = static_cast<int16_t>(nx * 256 + 128);\n            g.y = static_cast<int16_t>(ny * 256 + 128);\n            enter(nx, ny);\n            return true;",
                  "            enter(px, py);\n            return true;"),
    # ---- 找空格子：每条线的位图、三步和它们的先后 ----
    "norebuild": sub("        if (!linesStale_ && vertical == linesVertical_ && !lineFree_.empty()) return;", "        if (!lineFree_.empty()) return;"),
    "park_noclear": sub("        owner[cell(px, py)] = static_cast<uint16_t>(index + 1);\n        clearFree(px, py);", "        owner[cell(px, py)] = static_cast<uint16_t>(index + 1);"),
    "takeoff_noset": sub("        owner[cell(px, py)] = 0;\n        setFree(px, py);", "        owner[cell(px, py)] = 0;"),
    "hasroom_never": sub("            if (bits[i]) return true;\n        return false;", "            if (false) return true;\n        return false;"),
    "hasroom_h": sub("        if (line < 0 || line >= (fx == 0 ? h : w)) return false;", "        if (line < 0 || line >= h) return false;"),
    "nearest_far": sub("        return up - k < k - down ? up : down;", "        return up - k < k - down ? down : up;"),
    "nearest_tie": sub("        if (up - k == k - down) return bigFirst ? up : down;", "        if (up - k == k - down) return bigFirst ? down : up;"),
    "nearest_up_only": sub("        if (up < 0) return down;", "        if (up < 0) return -1;"),
    "nearest_off": sub("        if (m) up = i * 32 + __builtin_ctz(m);", "        if (m) up = i * 32 + __builtin_ctz(m) + 1;"),
    # 12-03 写的时候真出过的错：只找和自己同一个位置的前后两段，把「就挨在自己旁边」那一格漏掉了
    "nearest_skipself": sub("i == w0 ? ~((1u << bit) - 1u) : 0xFFFFFFFFu);", "i == w0 ? ~((2u << bit) - 1u) : 0xFFFFFFFFu);"),
    "nearest_wordwrap": sub("            if (m) up = i * 32 + __builtin_ctz(m);", "            if (m) up = i * 31 + __builtin_ctz(m);"),
    "nearest_downwrap": sub("            if (m) down = i * 32 + 31 - __builtin_clz(m);", "            if (m) down = i * 33 + 31 - __builtin_clz(m);"),
    "bigfirst_all": sub("    SAND_INLINE bool bigFirst() const { return fx == 0 ? fy > 0 : fx < 0; }", "    SAND_INLINE bool bigFirst() const { return fx == 0 ? fy < 0 : fx > 0; }"),
    "bigfirst_leftright": sub("    SAND_INLINE bool bigFirst() const { return fx == 0 ? fy > 0 : fx < 0; }", "    SAND_INLINE bool bigFirst() const { return fx == 0 ? fy > 0 : fx > 0; }"),
    # 12-03 真出过的两处：给第 2 步加了个「自己这条线上没有空格就跳过」的捷径（第 2 步横穿着线走，两者没关系）；
    # 换线的先后写成了按行号、列号排（重力朝左的时候反过来，成了先往重力那一头让）
    "step2_gate": sub("        for (int back = 13; inside(px - back * fx, py - back * fy); ++back) {   // 窗口里的那 12 格第 1 步看过了\n",
                      "        for (int back = 13; inside(px - back * fx, py - back * fy); ++back) {   // 窗口里的那 12 格第 1 步看过了\n            if (back == 13 && !hasRoom(home)) break;\n"),
    "lines_by_index": sub("        const int along = fx == 0 ? fy : fx;         // 重力是让线的下标（行号、列号）变大还是变小\n", "        const int along = 1;\n"),
    "lines_front_first": sub("                const int line = home + (pass ? dist : -dist) * along;", "                const int line = home + (pass ? -dist : dist) * along;"),
    "noownline": sub("            for (int dist = pass; dist < lines; ++dist) {   // 头一遍从自己这条线（距离 0）起\n", "            for (int dist = 1; dist < lines; ++dist) {\n"),
    "step2_from1": sub("        for (int back = 13; inside(px - back * fx, py - back * fy); ++back) {", "        for (int back = 1; inside(px - back * fx, py - back * fy); ++back) {"),
    "nostep2": cut("        for (int back = 13; inside(px - back * fx, py - back * fy); ++back) {", "        // 第 3 步：先自己这条线"),
    "nostep3": cut("        // 第 3 步：先自己这条线", "        return false;\n    }\n    SAND_INLINE bool park("),
    "nowindow": cut("        // 横着挪还在同一条线上，往后挪一格才换一条线\n", "        for (int back = 13; inside(px - back * fx, py - back * fy); ++back) {"),
    "noyield": cut("        // 横着挪还在同一条线上，往后挪一格才换一条线\n", "        return false;\n    }\n    SAND_INLINE bool park("),
    # 换回 12-02 那版的找法：第 2、3 步改成把整个屏幕一格一格扫一遍。行为一样（新旧逐帧对比过），就是晃起来太慢，
    # 由 test_sand_shake_cost 盯着
    "fullscan": lambda s: s[:s.index("        for (int back = 13; inside(px - back * fx, py - back * fy); ++back) {")] + (
        "        const int maxBack = fx == 0 ? h : w, maxSide = fx == 0 ? w : h;\n"
        "        for (int back = 13; back < maxBack; ++back) {\n"
        "            const int x = px - back * fx, y = py - back * fy;\n"
        "            if (!inside(x, y)) break;\n"
        "            ++landLooks;\n"
        "            if (isEmpty(x, y)) { cx = x; cy = y; return true; }\n"
        "        }\n"
        "        for (int pass = 0; pass < 2; ++pass) {\n"
        "            for (int back = 0; back < maxBack; ++back) {\n"
        "                const int st = pass ? back : -back;\n"
        "                for (int side = 0; side < maxSide; ++side) {\n"
        "                    for (int sign = 0; sign < (side ? 2 : 1); ++sign) {\n"
        "                        const int d = sign ? side : -side;\n"
        "                        const int x = px + st * fx + d * sx, y = py + st * fy + d * sy;\n"
        "                        ++landLooks;\n"
        "                        if (isEmpty(x, y)) { cx = x; cy = y; return true; }\n"
        "                    }\n"
        "                }\n"
        "            }\n"
        "        }\n"
    ) + s[s.index("        return false;\n    }\n    SAND_INLINE bool park("):],
    # ---- 飞着的沙一步挪几格 ----
    "seg_blocked_fly": sub("                    stopNow = true;\n                    break;\n", "                    break;\n"),
    "seg_nocheck": sub("            if (occupied(npx, npy)) {               // 要去的格子有停着的沙\n", "            if (false) {\n"),
    "seg_incell_lost": sub("                cx = nx;                            // 这一小段还没跨出这一格，只在格子里往边上挪了一点\n                cy = ny;\n", ""),
    "seg_blocked_home": sub("        if (!went) {\n            if (!stopNow) {", "        if (!went || stopNow) {\n            if (!stopNow) {"),
    "reach_gravity": lambda s: sub("((ay * g.gravity * reach) >> 7)", "((ay * g.gravity) >> 7)")(
        sub("((ax * g.gravity * reach) >> 7)", "((ax * g.gravity) >> 7)")(s)),      # 两个方向受的重力都没放大
    "reach_push": sub("const int push = g.maxSpeed * p.flySpeed * p.startSpeed >> 8;", "const int push = g.maxSpeed * p.startSpeed >> 8;"),
    "reach_slide": sub("const int k = slideScale(p.rest) * g.maxSpeed * p.flySpeed >> 8;", "const int k = slideScale(p.rest) * g.maxSpeed >> 8;"),
    "reach_kick": sub("const int kick = (g.maxSpeed * p.flySpeed >> 1) + 1;", "const int kick = (g.maxSpeed >> 1) + 1;"),
    "reach_jitter_y": sub("int vy = ((static_cast<int>(g.vy) * damp) >> 8) + ((ay * g.gravity * reach) >> 7) + (static_cast<int>(bits & mask) - j) * reach;",
                       "int vy = ((static_cast<int>(g.vy) * damp) >> 8) + ((ay * g.gravity * reach) >> 7) + (static_cast<int>(bits & mask) - j);"),
    # ---- 落地的计数（给声音用的） ----
    "nolanded_stop": sub("                ++moved;\n                ++landedCount;\n", "                ++moved;\n"),
    "nolanded_moved": sub("            g.dirty = 1;\n            ++landedCount;\n", "            g.dirty = 1;\n"),
    # ---- 声音该多响（core/sand_sound.h） ----
    "snd_nofade": ("sand_sound.h", sub("const float tau = target > level_ ? p.riseMs : p.fallMs;", "const float tau = p.riseMs;")),
    "snd_fade_fast": ("sand_sound.h", sub("const float tau = target > level_ ? p.riseMs : p.fallMs;", "const float tau = p.fallMs;")),
    "snd_nostop": ("sand_sound.h", sub("            if (quietMs_ >= p.stopMs) playing_ = false;\n", "")),
    "snd_nocap": ("sand_sound.h", sub("std::min(1.0f, static_cast<float>(std::max(landed, 0)) / static_cast<float>(std::max(p.full, 1)))",
                                      "static_cast<float>(std::max(landed, 0)) / static_cast<float>(std::max(p.full, 1))")),
    "snd_never": ("sand_sound.h", sub("            playing_ = true;\n", "")),
    "snd_noreset": ("sand_sound.h", sub("        level_ = 0.0f;\n        quietMs_ = 0.0f;\n        playing_ = false;\n", "")),
    "snd_noquiet": ("sand_sound.h", sub("            quietMs_ = 0.0f;\n            playing_ = true;\n", "            playing_ = true;\n")),
    "snd_always": ("sand_sound.h", sub("static_cast<float>(std::max(landed, 0))", "static_cast<float>(std::max(landed, 0) + 120)")),
    "noclip": sub("        if (vx > diag || vx < -diag) {", "        if (false) {"),
    "noclip2": sub("        } else if (vy > diag || vy < -diag) {", "        } else if (false) {"),
    "noclipboth": lambda s: sub("        } else if (vy > diag || vy < -diag) {", "        } else if (false) {")(
        sub("        if (vx > diag || vx < -diag) {", "        if (false) {")(s)),
    "nopause": sub("        if (g.delay) {                               // 还没轮到它动", "        if (false) {                               // 还没轮到它动"),
    "nowall": sub("                stopNow = wall;                     // 想出屏幕、被边挡住了的才要停\n", "                stopNow = false;\n"),
    "noshare": sub("    SAND_INLINE bool freeFor(int px, int py) const { return isEmpty(px, py) && airborne[cell(px, py)] == 0; }",
                   "    SAND_INLINE bool freeFor(int px, int py) const { return false; }"),
    "diagonal": sub("    const bool vertical = g.ay >= g.ax ? g.ay >= -g.ax : -g.ay >= g.ax;\n    g.fx = vertical ? 0 : (g.ax > 0 ? 1 : -1);\n    g.fy = vertical ? (g.ay > 0 ? 1 : -1) : 0;",
                     "    const int big = g.ax > 0 ? g.ax : -g.ax, up = g.ay > 0 ? g.ay : -g.ay;\n    g.fx = big * 7 < up * 4 ? 0 : (g.ax > 0 ? 1 : -1);\n    g.fy = up * 7 < big * 4 ? 0 : (g.ay > 0 ? 1 : -1);"),
    "nospeedvar": sub("g.maxSpeed = static_cast<uint8_t>(p.minSpeed + nextRandom(rng) % static_cast<uint32_t>(256 - p.minSpeed));", "g.maxSpeed = 255;"),
    "nojitter": sub("    int jitter = 8; ", "    int jitter = 1; "),
    # ---- 甩、平放、读数 ----
    "nokick": sub("                kick = dx * dx + dy * dy > kickThreshold * kickThreshold;", "                kick = false;"),
    "kickcool": sub("                if (kick) cooldown = kickCooldown;\n", ""),
    "wrongmap": sub("        gx = smoothY;\n        gy = smoothX;", "        gx = smoothX;\n        gy = smoothY;"),
    "flatkeep": sub("            direction_ = 0;\n            landAll();", "            direction_ = 0;"),
    "flatdrop": sub("        if (std::sqrt(gx * gx + gy * gy) < 0.3f) {", "        if (false) {"),
    "flattilt": sub("        if (std::sqrt(gx * gx + gy * gy) < 0.3f) {", "        if (std::sqrt(gx * gx + gy * gy) < 0.6f) {"),
}


def run(name):
    """改坏一处，编译，跑主机测试。返回（抓到没有， 一句话）。抓到没有是 caught、missed、broken 之一：
    broken 是这一处改坏项本身有问题（锚点对不上、编译不过），要改改坏项"""
    target, apply = MUTANTS[name] if isinstance(MUTANTS[name], tuple) else ("sand.h", MUTANTS[name])
    src = open(os.path.join(SRC, "core", target), encoding="utf-8").read()
    d = os.path.join(work, name)
    os.makedirs(os.path.join(d, "core"), exist_ok=True)
    try:
        out = apply(src)
    except AssertionError as e:
        return "broken", "改坏脚本出错：%s" % e
    if out == src:
        return "broken", "改动没有生效"
    open(os.path.join(d, "core", target), "w", encoding="utf-8").write(out)
    exe = os.path.join(d, "t")
    c = subprocess.run(["clang++", "-std=c++17", "-Wall", "-Wextra", "-I" + d, "-I" + SRC,
                        os.path.join(ROOT, "firmware", "test", "test_core.cpp"), "-o", exe], capture_output=True)
    if c.returncode != 0:
        err = [l for l in c.stderr.decode("utf-8", "replace").splitlines() if "error:" in l][:1]
        return "broken", "编译不过 " + (err[0][:70] if err else "")
    try:
        t = subprocess.run([exe], capture_output=True, timeout=900)
    except subprocess.TimeoutExpired:
        return "caught", "测试程序 900 秒跑不完"
    # 测试程序改坏了内存之后，打出来的东西里会有不成字的字节，不能按 UTF-8 严格解码
    fails = [l for l in t.stdout.decode("utf-8", "replace").splitlines() if l.startswith("FAIL")]
    if fails:
        return "caught", "失败 %2d 项  %s" % (len(fails), fails[0].split("  ", 1)[-1][:46])
    if t.returncode != 0:
        return "caught", "测试程序崩了（退出码 %d）" % t.returncode
    return "missed", "失败  0 项"


def main():
    only = sys.argv[1] if len(sys.argv) > 1 else ""
    names = [n for n in MUTANTS if not only or only in n]
    with ProcessPoolExecutor(max_workers=max(1, min(len(names), os.cpu_count() or 2))) as pool:
        results = dict(zip(names, pool.map(run, names)))
    caught, missed, broken = [], [], []
    for name in names:                                   # 按上面的顺序打出来，两次运行的结果好比
        status, text = results[name]
        print("  %-18s %s" % (name, text))
        {"caught": caught, "missed": missed, "broken": broken}[status].append(name)
    hard = [n for n in caught if "崩了" in results[n][1] or "跑不完" in results[n][1]]
    print("改坏 %d 处：抓到 %d 处（其中测试程序崩了或跑不完的 %d 处：%s）；没抓到 %d 处：%s；改坏项本身有问题 %d 处：%s" % (
        len(names), len(caught), len(hard), "、".join(hard) or "无", len(missed), "、".join(missed) or "无",
        len(broken), "、".join(broken) or "无"))


if __name__ == "__main__":
    main()
