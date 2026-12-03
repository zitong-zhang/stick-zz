# 沙子掉落加快 实施计划

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** 颠倒、进小程序时整层沙掉下来快 2 到 4 倍（快几倍由用户在设备上试了定），落下时散开的样子和停着的沙的规则不变。

**Architecture:** `core/sand.h` 的 `Params` 加 `flySpeed`（飞着的沙一步最多挪几格）。飞着的沙每一步的速度、重力、扰动、起飞和被甩的初速度按它放大；位置沿着路一小段一小段地挪，每段最多 1 格，每段都查要去的格子有没有停着的沙，被挡住就停在前头走过的最后一格上。停着的沙的逻辑不动。设计在 `docs/plans/2026-12-03-sand-fall-speed-design.md`。

**Tech Stack:** C++17（`core/sand.h`，与硬件无关），主机测试 `firmware/test/run_host_tests.sh`，变异测试 `firmware/test/mutate_sand.py`，Arduino 固件 `firmware/tools/build.sh [upload]`。

**开工前要知道的**（都是 12-03 核实过的）：

- 主机测试全过只说明写进测试的情形对了。1 倍时要和改之前逐帧一样，用新旧逐帧对比证明（Task 1 的 Step 7，工具是临时的，在 `/tmp/zz-sand-speed/oldnew/`）。
- Mac 上量出的各动作帧数：`/tmp/zz-sand-speed/measure.cpp`（原型版；实做之后把 include 指到仓库的 `core/sand.h` 再量一遍）。
- 带诊断的主程序留了一份在 `/tmp/zz-sand-preview/zz_stick.ino.diag`（12-03 量最终版耗时用的），干净的主程序和已提交的一样。**还原主程序之前先把要留的版本另存一份。**
- 烧录前先停串口监听；烧录和开始监听放同一个后台任务里；`upload` 必须是 `build.sh` 的第一个参数。
- 现在串口上挂着 12 小时的监听（任务 `bdt11owik`），烧之前先停它。

---

### Task 1：飞着的沙一步可以挪几格（默认还是 1 格，行为不变）

**Files:**
- Modify: `firmware/zz_stick/src/core/sand.h`（`Params`、`fly`、起飞和甩的初速度、检查用的 `launch`）
- Test: `firmware/test/test_core.cpp`、`firmware/test/mutate_sand.py`

**Step 1：写失败的测试**

在 `test_core.cpp` 里加两组，放在 `test_sand_no_push` 前面；`checkNearest` 后面、`test_sand_yield_order` 前面也可以，只要在 `sandCheck` 之后：

```cpp
// 飞着的沙一步能挪好几格（flySpeed）。前面第 1 格空着、第 2 格有停着的沙：它得停到第 1 格上，被第 2 格托住。
// 要是一步跳过去、被挡住就停在原地不动，它的前面还空着，下一步又被判成没托住、再起飞、再被挡住，原地打转，
// 永远停不下来（2026-12-03 的原型上出过：20 个种子里撞上一个）。1 到 4 格各查一遍
void test_sand_blocked_ahead() {
    for (int reach = 1; reach <= 4; ++reach) {
        SandRun run;
        auto& f = run.field;
        f.p.flySpeed = reach;
        f.p.steps = 2;
        CHECK(f.place(60, 64, 1));                      // 要落下去的那一粒
        CHECK(f.place(60, 66, 1));                      // 托着它的那一粒，贴着屏幕底边
        f.launch(0, 0, 600);                            // 朝下抛出去，每步想走 2.3 格多
        f.frame(0.97f, -0.03f, false);
        const sand::Grain& g = f.grains[0];
        if (g.flying || (g.x >> 8) != 60 || (g.y >> 8) != 65)
            printf("  一步 %d 格：那一粒%s在 (%d, %d)\n", reach, g.flying ? "还在空中，" : "停着，", g.x >> 8, g.y >> 8);
        CHECK(!g.flying);                               // 停下了
        CHECK((g.x >> 8) == 60 && (g.y >> 8) == 65);    // 停在第 1 格上
        f.frame(0.97f, -0.03f, false);
        CHECK(!g.flying && (g.y >> 8) == 65);           // 被托住了，不再起飞
        sandCheck(run, 2);
        CHECK(f.restless(0.97f, -0.03f) == 0);
    }
}

// 一步里每粒沙最多挪 flySpeed 格（一直在空中飞着的；停下来时让开到旁边不算）。它是沿着路一小段一小段挪的，
// 每一小段最多 1 格；那一小段一小段走对了没有，test_sand_blocked_ahead 和乱折腾那组盯着
void test_sand_one_cell() {
    for (int reach = 1; reach <= 4; ++reach) {
        SandRun run;
        run.field.p.steps = 1;                                 // 一次看一步
        run.field.p.flySpeed = reach;
        run.field.scatter(20261202u, 0.35f);
        const int n = static_cast<int>(run.field.grains.size());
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
```

`test_sand_one_cell` 是把原来那一组改写成 1 到 4 格各走一遍（原来的内容不变，只是外面多了一层循环，`> 1` 改成 `> reach`）。

在 `main()` 里 `test_sand_one_cell();` 后面加一行 `test_sand_blocked_ahead();`。

**Step 2：运行，确认失败**

运行：`firmware/test/run_host_tests.sh`
预期：编译不过，`error: no member named 'flySpeed'`、`no member named 'launch'`。

**Step 3：实现**

`core/sand.h`，`Params` 的最后一项后面加：

```cpp
    int flySpeed = 1;       // 飞着的沙一步最多挪几格（1 到 4）。1 是最初的一步一格。每粒沙的速度、受的重力、
                            // 随机扰动、起飞和被甩的初速度都按它放大；位置是一小段一小段挪过去的（见 fly）
```

`takeOff` 前面的起飞那一段、`slide`、`kickAll` 里三处初速度按它放大：

```cpp
            const int push = g.maxSpeed * p.flySpeed * p.startSpeed >> 8;
```
```cpp
            const int k = slideScale(p.rest) * g.maxSpeed * p.flySpeed >> 8;
```
```cpp
            const int kick = (g.maxSpeed * p.flySpeed >> 1) + 1;   // 朝哪边、多快都随机，最大是这粒沙最快速度的一半
```

把 `fly` 整个换成下面这份（S=1 时和原来逐处等价：三种情形——还在这一格里、去了别的格子、撞上了在原来那一格停下——走的路和计数都一样）：

```cpp
    // 在空中的一粒沙走一步：速度加上重力、减一点、加一点乱动，限到这粒沙自己的最快速度，再挪。
    // 一步最多挪 flySpeed 格，是沿着路一小段一小段挪过去的（每段最多 1 格），每一段都看要去的格子有没有停着的沙：
    // 撞上停着的沙或者屏幕边就停下（见 land），停在前头走过的最后一格上。挪了或者停下了，就给 moved 加一
    SAND_INLINE void fly(Grain& g, uint16_t index, int ax, int ay, uint32_t mask, int xMax, int yMax, int& moved) {
        const int j = p.jitter, damp = p.damping;
        const int reach = p.flySpeed < 1 ? 1 : p.flySpeed > 4 ? 4 : p.flySpeed;   // 一步最多挪几格
        const int opx = g.x >> 8, opy = g.y >> 8;
        if (g.delay) {                               // 还没轮到它动（这一步就耗掉最后一次等待的，接着往下飞）
            --g.delay;
            if (g.delay) return;
        }
        // 两个分量各自不超过这粒沙的最快速度；两个都大的时候（斜着飞）各压到它的 0.707 倍，
        // 合起来还是不超过最快速度。这样限，一小段里每个方向最多挪一格。
        // （按速度的大小来限要开平方，这颗芯片的浮点单元没有这条指令，每粒沙每步开一次太慢）
        // 重力、扰动、最快速度都按 reach 放大：一步挪 reach 格，就像时间走了 reach 步，只是每一步只算一次速度
        uint32_t bits = nextRandom(rng);
        int vx = ((static_cast<int>(g.vx) * damp) >> 8) + ((ax * g.gravity * reach) >> 7) + (static_cast<int>(bits & mask) - j) * reach;
        bits >>= 16;
        int vy = ((static_cast<int>(g.vy) * damp) >> 8) + ((ay * g.gravity * reach) >> 7) + (static_cast<int>(bits & mask) - j) * reach;
        const int ms = g.maxSpeed * reach;
        const int diag = ms * 181 >> 8;                // 181/256 约等于 0.707
        if (vx > diag || vx < -diag) {
            if (vy > diag || vy < -diag) {
                vx = vx > 0 ? (vx > diag ? diag : vx) : (vx < -diag ? -diag : vx);
                vy = vy > 0 ? (vy > diag ? diag : vy) : (vy < -diag ? -diag : vy);
            } else {
                vx = vx > 0 ? (vx > ms ? ms : vx) : (vx < -ms ? -ms : vx);
            }
        } else if (vy > diag || vy < -diag) {
            vy = vy > 0 ? (vy > ms ? ms : vy) : (vy < -ms ? -ms : vy);
        }
        g.vx = static_cast<int16_t>(vx);
        g.vy = static_cast<int16_t>(vy);
        // 位置：一小段一小段地挪。第 k 段的终点在整步的 k/reach 处，用 256/reach 的倒数乘出来，不做除法
        // （这颗芯片上除法是软件算的）
        static constexpr uint8_t kShare[5] = {0, 256, 128, 85, 64};
        int32_t cx = g.x, cy = g.y;                 // 到现在挪到哪了
        int cpx = opx, cpy = opy;
        bool stopNow = false, went = false;         // 这一步走完要停下；有没有挪出原来那一格
        for (int k = 1, part = kShare[reach]; k <= reach && !stopNow; ++k, part += kShare[reach]) {
            const bool last = k == reach;
            int32_t nx = last ? g.x + vx : g.x + ((vx * part) >> 8);   // 这一小段想到哪
            int32_t ny = last ? g.y + vy : g.y + ((vy * part) >> 8);
            bool wall = false;
            if (nx < 0) { nx = 0; wall = true; }
            else if (nx > xMax) { nx = xMax; wall = true; }
            if (ny < 0) { ny = 0; wall = true; }
            else if (ny > yMax) { ny = yMax; wall = true; }
            int npx = nx >> 8, npy = ny >> 8;
            if (npx == cpx && npy == cpy) {
                cx = nx;                            // 这一小段还没跨出这一格，只在格子里往边上挪了一点
                cy = ny;
                stopNow = wall;                     // 想出屏幕、被边挡住了的才要停
                continue;
            }
            if (occupied(npx, npy)) {               // 要去的格子有停着的沙
                bool slipped = false;
                if (npx != cpx && npy != cpy) {     // 斜着撞上：试着只走一个轴
                    const bool xFirst = std::abs(vx) >= std::abs(vy);
                    for (int t = 0; t < 2 && !slipped; ++t) {
                        const bool tryX = (t == 0) == xFirst;
                        const int ox = tryX ? npx : cpx, oy = tryX ? cpy : npy;
                        if (occupied(ox, oy)) continue;
                        if (tryX) ny = cy; else nx = cx;
                        npx = ox;
                        npy = oy;
                        slipped = true;
                    }
                }
                if (!slipped) {                     // 哪边都走不了：停在前头走过的最后一格上
                    stopNow = true;
                    break;
                }
            }
            cx = nx;                                // 这一小段走成了
            cy = ny;
            cpx = npx;
            cpy = npy;
            went = true;
        }
        if (!went) {
            if (!stopNow) {                         // 还在这一格里，只挪了不到一格
                g.x = static_cast<int16_t>(cx);
                g.y = static_cast<int16_t>(cy);
                ++moved;
                return;
            }
            leave(opx, opy);                        // 一步都没挪出去就撞上了：在原来那一格停下
            if (land(g, index, opx, opy)) {
                ++moved;
                // 刚停下的沙自己进名单：停下的地方前面要是空的，下一步还得掉。
                // 挨着它的不用叫醒：多了一粒停着的沙，只会让别的沙更不能动，不会让哪粒能动
                g.dirty = 1;
                wakeList.push_back(static_cast<uint16_t>(index + 1));
            } else {
                enter(opx, opy);                    // 没停成：还在空中
            }
            return;
        }
        leave(opx, opy);
        g.x = static_cast<int16_t>(cx);
        g.y = static_cast<int16_t>(cy);
        enter(cpx, cpy);
        ++moved;
        if (!stopNow) return;
        leave(cpx, cpy);                            // 不在空中了
        if (land(g, index, cpx, cpy)) {
            g.dirty = 1;
            wakeList.push_back(static_cast<uint16_t>(index + 1));
        } else {
            enter(cpx, cpy);                        // 没停成：还在空中
        }
    }
```

`landingSpot` 后面加检查用的 `launch`：

```cpp
    // 检查用的：把第 index 粒停着的沙按 vx、vy（每步走多少，1 格 = 256）抛到空中，不等、不带别的初速度
    void launch(size_t index, int vx, int vy) {
        Grain& g = grains[index];
        makeRoom(grains.size());
        const int px = g.x >> 8, py = g.y >> 8;
        takeOff(g, static_cast<uint16_t>(index), px, py);
        enter(px, py);
        g.vx = static_cast<int16_t>(vx);
        g.vy = static_cast<int16_t>(vy);
        g.delay = 0;
        flyingCount = static_cast<int>(aloft.size());
    }
```

**Step 4：运行，确认通过**

运行：`firmware/test/run_host_tests.sh`
预期：`全部通过（0 项失败）`。默认 `flySpeed = 1`，其余各组的数一个都不该变。

**Step 5：1 到 4 格各跑一遍乱折腾和晃动的开销**

`test_sand_chaos` 里摆场景的那一行后面加 `run.field.p.flySpeed = 1 + scene / 8;`（前 8 个场景 1 格……后 8 个 4 格；后 8 个本来沙就是六成，挤在一格里的沙多）。注释补一句。

`test_sand_shake_cost`：把函数体里「一种晃法晃 600 帧、返回最忙的一帧看了多少格」抽成 `long shakeWorst(int mode, int reach)`，原来的六种照旧用 `reach = 1`，再加：

```cpp
    // 快 2 到 4 倍的时候飞得快，每帧落地的沙更密，找空格子的量更大（12-03 在 Mac 上量的是 20 万到 26 万格）。
    // 拿最忙的两种晃法在 2、3、4 格上各量一遍，一样不能超过 30 万格
    for (int reach = 2; reach <= 4; ++reach) {
        for (int mode : {0, 2}) {
            const long worst = shakeWorst(mode, reach);
            if (worst >= 300000) printf("  一步 %d 格，「%s」找空格子看了 %ld 格\n", reach, modes[mode], worst);
            CHECK(worst < 300000);
        }
    }
```

原来六种的门槛也从 25 万改成 30 万（它防的是换回整屏扫描那种 926 万格的退步，1 格的时候量出来是 13.9 万）。

运行：`firmware/test/run_host_tests.sh`，预期全过。要是 2 到 4 格上有「该动的沙不在名单上」「没停稳」「沙屏不自洽」，先开跟踪查那一步，别改门槛。

**Step 6：变异测试**

`mutate_sand.py` 的找格子那一节后面加：

```python
    # ---- 飞着的沙一步挪几格 ----
    "seg_blocked_fly": sub("                    stopNow = true;\n                    break;\n", "                    break;\n"),
    "seg_nocheck": sub("            if (occupied(npx, npy)) {               // 要去的格子有停着的沙\n", "            if (false) {\n"),
    "seg_incell_lost": sub("                cx = nx;                            // 这一小段还没跨出这一格，只在格子里往边上挪了一点\n                cy = ny;\n", ""),
    "seg_blocked_home": sub("        if (!went) {\n            if (!stopNow) {", "        if (!went || stopNow) {\n            if (!stopNow) {"),
    "reach_gravity": sub("((ax * g.gravity * reach) >> 7)", "((ax * g.gravity) >> 7)"),
    "reach_push": sub("const int push = g.maxSpeed * p.flySpeed * p.startSpeed >> 8;", "const int push = g.maxSpeed * p.startSpeed >> 8;"),
```

`seg_blocked_home`：被挡住时退回原来那一格（就是原型上原地打转的那种）。`seg_incell_lost`：在格子里挪的那一点点弄丢。

运行：`/usr/bin/python3 firmware/test/mutate_sand.py seg` 和 `… reach`，预期 `seg_blocked_fly`、`seg_nocheck`、`seg_incell_lost`、`seg_blocked_home` 抓到；`reach_*` 两处默认是 1 格、乘不乘没区别，没抓到是应当的（定了倍数之后再跑一次整套）。

**Step 7：1 倍时和改之前逐帧一样（临时的工具，不入库）**

```bash
mkdir -p /tmp/zz-sand-speed/oldnew/old/core
cd /Users/yiyi/stick-zz && git show HEAD:firmware/zz_stick/src/core/sand.h > /tmp/zz-sand-speed/oldnew/old/core/sand.h
```

把那份旧副本的名字空间改成 `oldsand`（`namespace sand {`、`}  // namespace sand` 两处）。对比程序照 `/tmp/zz-sand-preview/oldnew/oldnew.cpp` 的路子重写一份不带跟踪的：两个头文件都包含进来，同一串读数（只用一个 `Tilt`）喂给两屏沙，每走一帧比每一粒沙的 `x、y、vx、vy、flying、delay` 和最后的画面；读数随机地慢转、跳、平放、来回甩，四分之一的场景沙量六成，一共 300 帧，最后立着放好要停稳。

运行 200 + 1000 个场景，预期 `不一样 0 处`。不一样就开跟踪（12-03 的做法：在两边的 `fly` 里打每一粒的起点、速度、终点），查到是改错了还是旧代码本来如此。

**Step 8：在 Mac 上重量各动作（实做版）**

把 `/tmp/zz-sand-speed/measure.cpp` 的 `flyMode` 去掉、`flyScale` 改成 `flySpeed`，`-I` 指到 `firmware/zz_stick/src`，跑 `./measure 20`。预期和设计文档里那张表对得上（颠倒九成落地：现在 40 帧、2 格 27、3 格 22、4 格 20）。

**Step 9：Commit** `feat(firmware): 飞着的沙一步可以挪几格（先还是一格）`

提交 `core/sand.h`、`test_core.cpp`、`mutate_sand.py`。

**实做记录**（2026-12-03）：

- `test_sand_blocked_ahead` 写错过两回，都是测试自己的错：托着它的先摆了一粒沙，可一粒沙是尖顶，落上去的沙会从顶上滑走，改成贴着屏幕底边的 9 格平地；`Field::frame`、`restless` 收的是重力沿屏幕 x、y 的分量（立着是 `(-0.03, 0.97)`），不是读数，一开始照 `SandRun` 的读数写成了朝右。
- `launch` 里要先 `rebuildLines()`：起飞会改位图，还没走过帧的沙屏位图没建，一改就崩。
- 多加了一组 `test_sand_fall_speed`：N 格落稳的帧数要少于 1 格的 (1/N + 0.25) 倍；一粒飞得最快的沙匀速之后 6 步走 6×N 格（最快速度和受的重力确实按倍数放大）。
- 变异测试 67 处抓到 53 处。新加的 9 处里 `seg_*` 4 处、`reach_gravity` 抓到；`reach_push`、`reach_slide`、`reach_kick`、`reach_jitter_y` 没抓到：起飞的初速度、滑的初速度、甩的速度、竖直方向的扰动没按倍数放大，各动作只差一两步，测试盯不住。`reach_gravity` 头一回只改了横向的重力，竖直落下的测试看不见，改成两个方向都改才被抓到。
- 1 倍时的新旧逐帧对比：200 + 1000 个场景、36.6 万帧，0 处不一样（比的位置、速度、在不在空中、还要等几步、在不在名单上、在动和在空中的数、最后的画面）。
- 实做版各动作的帧数（20 个种子）和设计文档那张表一样：进小程序九成落地 / 停稳，1 格 23 / 42 帧，2 格 12 / 22，3 格 9 / 15，4 格 7 / 12；颠倒九成落地 / 停稳，40 / 55，27 / 33，22 / 25，20 / 22；最厚都是 47 到 49 行。

---

### Task 2：真机上量每个倍数的耗时（诊断，不入库）

**Step 1：写诊断。** 复制干净的主程序到 `/tmp/zz-sand-preview/zz_stick.ino.clean`（确认和 `git show HEAD:firmware/zz_stick/zz_stick.ino` 一样），照 `/tmp/zz-sand-preview/zz_stick.ino.diag` 的做法加诊断，外面套一层 `for (int speed = 1; speed <= 4; ++speed)`：`field->p.flySpeed = speed` 之后重新 `scatter`，每段打印里带上倍数。每个倍数量：落下、颠倒、转向（各 100、100、200 帧），六种晃法各 300 帧，晃完放回立着。诊断版另存一份到 `/tmp/zz-sand-preview/zz_stick.ino.diag-speed`。

**Step 2：烧录并收集。** 停掉串口监听，烧录和监听 420 秒放同一个后台任务。预期每个倍数 11 行 `DIAG`。

**Step 3：读数，记进设计文档。** 落下、颠倒、转向的物理平均和最慢；六种晃法的物理最慢和超过 50 毫秒的帧数。要是某个倍数晃动最忙的一帧比 1 倍时多了 0.1 秒以上，先告诉用户，再往下做。

**Step 4：还原主程序**（先确认诊断版另存了），`git diff --stat -- firmware/zz_stick/zz_stick.ino` 应当是空的。

**实做记录**（2026-12-03）：诊断版另存在 `/tmp/zz-sand-preview/zz_stick.ino.diag-speed`，22:31 烧的，四个倍数的数都在设计文档的「代价」里。晃动最忙的单帧没怎么变（123 到 133 毫秒），变重的是平均（1 格 21 到 34 毫秒，4 格 40 到 79 毫秒）：照 Step 3 先告诉了用户，再往下做。

---

### Task 3：试速版给用户挑（需要用户）

**Files:**
- Modify（临时的，不提交）：`firmware/zz_stick/src/apps/sand.cpp`、`sand_screen.h`、`sand_screen.cpp`

**Step 1：屏幕左上角的倍数。** `sand_screen.h` 的 `pushMicros` 后面加：

```cpp
// 试速版（临时的）：屏幕左上角写一行字。每次推屏之前画到画布上，所以沙子从底下过也不会把字冲掉
void setLabel(const char* text);
```

`sand_screen.cpp`：`g_pushMicros` 后面加 `const char* g_label = "";`，`flush()` 里推屏之前加：

```cpp
    if (g_pixels && g_label[0]) {                  // 试速版（临时的）
        g_canvas.fillRect(0, 0, 56, 28, TFT_BLACK);
        ui::text(g_canvas, g_label, 4, 2, TFT_WHITE, 2);
    }
```

文件末尾 `pushMicros` 的定义后面加 `void setLabel(const char* text) { g_label = text; }`。

**Step 2：K1 切换。** `sand.cpp` 里加：

```cpp
// ---- 试速版（临时的）：按 K1 在 1、2、3、4 倍之间切换，屏幕左上角写着现在的倍数。用户挑好之后删 ----
constexpr int kSpeeds[] = {1, 2, 3, 4};
int g_speedIndex = 0;

void key1(bool down) {
    if (!down) return;
    g_speedIndex = (g_speedIndex + 1) % 4;
    enter();                                      // 重新洒一屏，落下这一段马上就能看到
    Serial.printf("sand: speed=%d\n", g_sand.p.flySpeed);
}
```

`enter()` 开头加：

```cpp
    g_sand.p.flySpeed = kSpeeds[g_speedIndex];    // 试速版（临时的）
    char label[4];
    snprintf(label, sizeof label, "x%d", kSpeeds[g_speedIndex]);
    sand_screen::setLabel(label);
```

最后一行改成 `App sandApp = {"sand", "沙子", enter, exit, tick, key1, nullptr, nullptr};`。

**Step 3：烧录。** 主机测试（`sand.cpp` 不在主机测试里，还是要跑一遍确认没碰坏别的）、编译、停监听、烧录和 12 小时监听放同一个后台任务。

**Step 4：请用户试。** 告诉用户：进沙子小程序，按 K1 切换 1 到 4 倍，看颠倒时掉落的快慢，也晃一晃；挑一个，再告诉我哪个倍数晃的时候卡得厉害。用户说之前不动手。

**Step 5：读串口。** 用户试完，按 `sand: speed=N` 分段，看每个倍数下流动时的帧率和最忙的一帧。

**实做记录**（2026-12-03）：加试速代码、撤掉用它的是 `/tmp/zz-sand-speed/trial_patch.py`（`apply`、`remove` 两个动作；`remove` 之后三个文件和 `HEAD` 一样）。屏幕上那行字第一版存的是一个临时变量的地址，22:39 烧上去之后自查看出来，改成存一份拷贝，22:42 重烧。用户把 1 到 4 倍都试了（各 8、58、21、17 秒），说「用2倍速吧」。手里量的数在设计文档的「选定」里。

---

### Task 4：定死倍数，收尾

**Step 1：定死。** `Params` 里 `flySpeed` 改成用户选的数；把 Task 3 加的试速代码全删掉（`sand.cpp`、`sand_screen.h`、`sand_screen.cpp`），`git diff` 里不该再有「试速版」。

**Step 2：重量、调门槛。** 默认的倍数变了，`test_sand_fall`、`turn`、`still`、`kick`、`block`、`dense` 里按 1 格量出来的门槛都要重新量：把实际的数打出来，再定新的（先怀疑实现，查下去多半是测试的数该改了）。要留意的几条：头两帧比第四帧慢（在加速）、不到两秒落定、颠倒时最厚比落定时厚 13 行以上、转过去 200 帧之内停住、甩完落定的时间。

**Step 3：注释和文档。** `core/sand.h` 开头「改了五处」补上这一处和量出来的数；`sand.cpp` 开头的数；设计文档末尾记「选了 N 倍」和真机上的数；主计划 Task 14 末尾加一小节指向这份设计和计划；`test_sand_shake_cost` 的注释按定下的倍数量出来的数改。

**Step 4：整套变异测试。** `/usr/bin/python3 firmware/test/mutate_sand.py`，`reach_*` 两处这时候该抓到了；没抓到的逐个弄清原因，记进主计划。

**Step 5：烧最终版、请用户复验。** 还原后的主程序、主机测试全过、编译、停监听、烧录和 12 小时监听放同一个后台任务。请用户看：进小程序、颠倒、倾斜、晃一晃。读串口。

**Step 6：Commit** `feat(firmware): 沙子掉落加快`

之后回到主计划的 Task 15。

**实做记录**（2026-12-03）：

- 改的门槛只有五处，别的按 1 格量的门槛在 2 格下照样成立：进小程序落定、颠倒落定从 60 帧收到 40 帧；转向四个方向收到 150、150、200、150 帧。甩的那一组原来查「一帧走完九成以上还在空中」，2 格下一帧走完只有 84% 在空中（已经落回去几百粒），改成把那一帧拆成三步、第一步走完就查。
- `test_sand_shake_cost` 的六种晃法改成按默认速度量（2 格：1.6 万到 19.8 万格），另外在 1、3、4 格上量最忙的两种。
- 整套变异测试 67 处抓到 57 处，没抓到的 10 处都弄清了原因（设计文档的「选定」里列着）。
