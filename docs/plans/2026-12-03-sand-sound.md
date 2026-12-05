# 沙子的声音 实施计划

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** 沙子流动、落下的时候有沙沙声，动得越多越响，停稳了就没声；音色和音量由用户在设备上挑。

**Architecture:** 脚本合成一段能无缝循环的沙沙声存进 Flash，沙子小程序里用 `M5.Speaker` 的第 7 路循环播放，每帧按「这一帧落地的沙粒数」调这一路的音量，静下来就停掉。落地的计数在 `core/sand.h`，响度的映射和开关在 `core/sand_sound.h`（都与硬件无关，Mac 上能测），放声音在 `apps/sand.cpp`。设计在 `docs/plans/2026-12-03-sand-sound-design.md`。

**Tech Stack:** C++17，主机测试 `firmware/test/run_host_tests.sh`，变异测试 `firmware/test/mutate_sand.py`，素材脚本 `firmware/tools/make_sand_sound.py`（只用标准库），Arduino 固件 `firmware/tools/build.sh [upload]`，M5Unified 0.3.1 的 `M5.Speaker`。

**开工前要知道的**（都是 2026-12-03 核实过的）：

- `M5.Speaker` 的接口（库的源码 `~/Documents/Arduino/libraries/M5Unified/src/utility/Speaker_Class.hpp`、`.inl`）：`playWav(数据, 长度, 重复次数 = 1, 通道 = -1, 不等当前声音 = false)`，**重复次数给 0 是无限循环**，不占主循环；`setChannelVolume(通道, 0 到 255)` 马上生效；`stop(通道)`。一共 8 路，自动挑通道的声音从 7 往下找空路。
- 主音量 190（电池供电的上限以内），开机提示音那一下临时换成 96。别改主音量。
- 木鱼声的生成脚本 `firmware/tools/make_muyu.py` 和它的产物 `src/assets/muyu_wav.h` 是这件事的样板：带 44 字节文件头的 WAV 包成 `const uint8_t` 数组。
- 加声音之前（2 倍速、没声音）真机上的数，诊断的办法和带诊断的主程序模板在 `/tmp/zz-sand-preview/zz_stick.ino.diag-speed`，干净的主程序在 `/tmp/zz-sand-preview/zz_stick.ino.clean`（和 `git show HEAD:firmware/zz_stick/zz_stick.ino` 一样）：

  | 动作 | 停稳 | 物理平均 / 最慢 |
  |---|---|---|
  | 落下 | 21 帧 | 11 / 34 毫秒 |
  | 颠倒 | 34 帧 | 22 / 32 |
  | 转向 | 127 帧 | 20 / 45 |
  | 晃（六种） | | 29 到 56 / 最忙的单帧 119 |

- 烧录前先停串口监听（现在挂着的是任务 `baj8swtmy`）；烧录和开始监听放同一个后台任务里；`upload` 必须是 `build.sh` 的第一个参数。**还原主程序之前先把要留的版本另存一份。**
- 进沙子小程序要按 K2，自己做不了。要自己量，就用开机 3 秒后自动跑的诊断。

---

### Task 1：声音素材

**Files:**
- Create: `firmware/tools/make_sand_sound.py`
- Generated: `firmware/zz_stick/src/assets/sand_wav.h`
- Test: `firmware/test/test_core.cpp`

**Step 1：写失败的测试**

`test_core.cpp` 开头的 `#include` 里加 `#include "assets/sand_wav.h"`（测试的 `-I` 指到 `firmware/zz_stick/src`）。`sandCheck` 之后加：

```cpp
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
    for (int s : v) { peak = std::max(peak, std::abs(s)); energy += 1LL * s * s; }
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
    checkSandWav(kSandA, kSandALen, "A 细沙");
    checkSandWav(kSandB, kSandBLen, "B 中等");
    checkSandWav(kSandC, kSandCLen, "C 粗沙带颗粒");
}
```

`main()` 里 `test_sand_tilt();` 后面加 `test_sand_wav();`。

**Step 2：运行，确认失败**

运行：`firmware/test/run_host_tests.sh`
预期：编译不过，`fatal error: 'assets/sand_wav.h' file not found`。

**Step 3：写脚本，生成**

`firmware/tools/make_sand_sound.py`：

```python
#!/usr/bin/env python3
# 合成沙子的「沙沙」声，输出 zz_stick/src/assets/sand_wav.h；另存 firmware/test/build/sand_X.wav，可以先用 afplay 在 Mac 上听
# 用法: python3 firmware/tools/make_sand_sound.py [--variants A,B,C] [--no-wav]
# 一段能无缝循环的噪声：白噪声滤成一段频带，乘上十几到五十毫秒随机变一次的包络（不然是一片死板的「嘶——」），
# 最后 80 毫秒和开头交叉淡化，接回去没有缝。只用标准库，/usr/bin/python3 就能跑。
#
# 三种音色（2026-12-03 的原型上量过能量在各个频段的分布）：
#   A 细沙          1.2kHz 以上：1 到 8kHz 占八成，最亮，「沙沙」
#   B 中等          0.7 到 4kHz：0.3 到 4kHz 占七成，不那么刺，「唰唰」
#   C 粗沙带颗粒    0.5 到 3kHz，叠上随机的一颗颗短脉冲：闷一些，里面有「嗒嗒」
# 小喇叭上的听感和 Mac 上不一样，以设备上为准。用户挑定之后只留选中的那一种（--variants）。
import argparse
import math
import os
import random
import struct

HERE = os.path.dirname(os.path.abspath(__file__))       # firmware/tools
ROOT = os.path.dirname(HERE)                             # firmware/
DEFAULT_OUT = os.path.join(ROOT, "zz_stick", "src", "assets", "sand_wav.h")
DEFAULT_WAV_DIR = os.path.join(ROOT, "test", "build")

RATE = 22050                                             # 库对 StickS3 扬声器的输出就是这个采样率
SECONDS = 1.6
LOOP_FADE = 0.08                                         # 首尾交叉淡化的长度（秒）
PEAK = 0.70                                             # 最响的采样占满幅度的比例
RMS = 0.20                                              # 整段的均方根占满幅度的比例（颗粒声限幅之后可能到不了峰值）

# 每种音色：高通的截止频率和遍数、低通的截止频率和遍数（一阶滤波每多走一遍陡 6 分贝一个倍频程）、颗粒的密度
VARIANTS = {
    "A": ("细沙", 1200.0, 2, 8000.0, 2, 0.0),
    "B": ("中等", 700.0, 2, 4000.0, 3, 0.0),
    "C": ("粗沙带颗粒", 500.0, 2, 3000.0, 3, 0.12),
}


def highpass(x, rate, hz, times):
    """一阶高通走 times 遍。系数 a = RC / (RC + dt)，RC = 1 / (2πf)"""
    a = rate / (2 * math.pi * hz + rate)
    for _ in range(times):
        y = 0.0
        prev = x[0]
        out = []
        for v in x:
            y = a * (y + v - prev)
            prev = v
            out.append(y)
        x = out
    return x


def lowpass(x, rate, hz, times):
    """一阶低通走 times 遍。系数 b = dt / (RC + dt)"""
    b = 2 * math.pi * hz / (2 * math.pi * hz + rate)
    for _ in range(times):
        y = x[0]
        out = []
        for v in x:
            y += b * (v - y)
            out.append(y)
        x = out
    return x


def synth(hp, hp_times, lp, lp_times, crackle, rate=RATE, seconds=SECONDS, seed=11):
    """返回一段能无缝循环的 16 位采样"""
    rng = random.Random(seed)                            # 固定种子，每次合成的结果一样
    n = int(rate * seconds)
    fade = int(rate * LOOP_FADE)
    total = n + fade                                     # 多做出一截，用来和开头对拼
    x = [rng.uniform(-1, 1) for _ in range(total)]
    x = lowpass(highpass(x, rate, hp, hp_times), rate, lp, lp_times)
    bed = max(abs(v) for v in x) or 1.0
    x = [v / bed * 0.5 for v in x]                       # 底噪先归一，下面往上叠颗粒
    if crackle > 0:                                      # 一颗一颗的：随机时刻的短脉冲，各自不到一毫秒就衰掉
        step = max(1, int(rate * 0.0004))
        for i in range(0, total, step):
            if rng.random() < crackle:
                amp = rng.uniform(0.2, 1.0) ** 2
                for k in range(int(rate * 0.003)):
                    if i + k < total:
                        x[i + k] += amp * 1.2 * rng.uniform(-1, 1) * math.exp(-k / (rate * 0.0008))
    # 起伏：慢的随机包络，十几到五十毫秒变一次目标，中间线性过渡
    env = []
    cur = rng.uniform(0.5, 1.0)
    nxt = cur
    seg = 0
    seg_len = int(rate * 0.03)
    for _ in range(total):
        if seg == 0:
            cur, nxt = nxt, rng.uniform(0.5, 1.0)
            seg_len = int(rate * rng.uniform(0.012, 0.05))
        t = seg / seg_len
        env.append(cur * (1.0 - t) + nxt * t)
        seg = (seg + 1) % seg_len
    x = [v * e for v, e in zip(x, env)]
    # 软限幅，再按均方根归一：颗粒不会把峰值顶得老高、把底噪压得很低
    x = [math.tanh(v * 1.5) for v in x]
    rms = math.sqrt(sum(v * v for v in x) / len(x))
    x = [v * RMS / rms for v in x]
    top = max(abs(v) for v in x)
    if top > PEAK:
        x = [v * PEAK / top for v in x]
    # 首尾交叉淡化：最后 fade 个采样和开头 fade 个采样对拼，拼完正好 n 个，接回去没有缝
    out = []
    for i in range(n):
        if i < fade:
            t = i / fade
            out.append(x[i] * t + x[n + i] * (1.0 - t))
        else:
            out.append(x[i])
    return [round(max(-1.0, min(1.0, v)) * 32767) for v in out]


def wav_bytes(samples, rate):
    """标准的 44 字节文件头加 PCM 数据。M5.Speaker.playWav 认的是这种带头的 WAV"""
    pcm = struct.pack("<%dh" % len(samples), *samples)
    return (b"RIFF" + struct.pack("<I", 36 + len(pcm)) + b"WAVEfmt "
            + struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16)
            + b"data" + struct.pack("<I", len(pcm)) + pcm)


def emit(path, chunks):
    """chunks：[(数组名, 说明, WAV 的字节)，…]，写成一个头文件"""
    out = [
        "// 由 tools/make_sand_sound.py 生成，不要手改",
        "#pragma once",
        "// 沙子的沙沙声：22050Hz、16 位、单声道、1.6 秒、能无缝循环的 WAV，带 44 字节的文件头（playWav 要带头的数据）",
    ]
    for name, what, data in chunks:
        out += [f"// {name}：{what}，{len(data)} 字节", f"const uint8_t {name}[] = {{"]
        for i in range(0, len(data), 16):
            out.append("  " + ", ".join(f"0x{x:02X}" for x in data[i:i + 16]) + ",")
        out += ["};", f"const unsigned int {name}Len = {len(data)};"]
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "\n")


def main():
    parser = argparse.ArgumentParser(description="合成沙子的沙沙声，生成 sand_wav.h")
    parser.add_argument("--variants", default="A,B,C", help="要哪几种音色，逗号隔开（A、B、C）")
    parser.add_argument("--out", default=DEFAULT_OUT, help="输出的头文件路径")
    parser.add_argument("--no-wav", action="store_true", help="不另存 WAV")
    args = parser.parse_args()
    chunks = []
    for key in [k.strip().upper() for k in args.variants.split(",") if k.strip()]:
        what, hp, hp_times, lp, lp_times, crackle = VARIANTS[key]
        data = wav_bytes(synth(hp, hp_times, lp, lp_times, crackle), RATE)
        chunks.append((f"kSand{key}", f"音色 {key} {what}（高通 {hp:.0f}Hz、低通 {lp:.0f}Hz）", data))
        if not args.no_wav:
            os.makedirs(DEFAULT_WAV_DIR, exist_ok=True)
            with open(os.path.join(DEFAULT_WAV_DIR, f"sand_{key}.wav"), "wb") as f:
                f.write(data)
    emit(args.out, chunks)
    for name, what, data in chunks:
        print(f"{name}：{what}，{len(data)} 字节")
    print(f"  写出 {args.out}")
    if not args.no_wav:
        print(f"  试听：afplay {DEFAULT_WAV_DIR}/sand_A.wav")


if __name__ == "__main__":
    main()
```

运行：`/usr/bin/python3 firmware/tools/make_sand_sound.py`
预期输出三行 `kSandA：音色 A 细沙（高通 1200Hz、低通 8000Hz），70588 字节` 之类。

**Step 4：运行，确认通过**

运行：`firmware/test/run_host_tests.sh`，预期 `全部通过（0 项失败）`。

**Step 5：Commit** `feat(firmware): 沙沙声的素材和生成脚本`

**实做记录**（2026-12-03）：照计划做的，一次过。三种各 70604 字节。

提交 `firmware/tools/make_sand_sound.py`、`firmware/zz_stick/src/assets/sand_wav.h`、`firmware/test/test_core.cpp`。

---

### Task 2：落地的沙粒数和该多响

**Files:**
- Create: `firmware/zz_stick/src/core/sand_sound.h`
- Modify: `firmware/zz_stick/src/core/sand.h`（`landedCount`）
- Test: `firmware/test/test_core.cpp`

**Step 1：写失败的测试**

`test_core.cpp` 的 `#include "core/sand.h"` 后面加 `#include "core/sand_sound.h"`。`test_sand_fall_speed` 前面加两组：

```cpp
// 每一帧落地的沙粒数（给声音用的）：在空中飞的时候是 0，停下来的那一帧是 1，之后又是 0。平放时被就地按停的不算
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
}

// 沙子的声音该多响：跟着每一帧落地的沙粒数走。没沙落地就不出声也不放；有落地就开始放；落地越多越响，到上限为止；
// 落地停了以后淡下去，过了半秒把这一路关掉；再有沙落地又放。帧长变了，淡下去用的时间差不多
void test_sand_sound_level() {
    sand::SoundLevel s;
    CHECK(!s.playing());
    CHECK(s.update(0, 30) == 0);
    CHECK(!s.playing());                                // 一直没动：不放、不响
    CHECK(s.update(3, 30) > 0);
    CHECK(s.playing());                                 // 有沙落地：开始放
    int last = 0;
    bool rising = true;
    for (int landed : {1, 5, 20, 60, 120, 400}) {       // 落地越多越响
        sand::SoundLevel t;
        const int v = t.update(landed, 30);
        if (v <= last) rising = false;
        last = v;
    }
    CHECK(rising);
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
    CHECK(gframes >= 15 && frames >= gframes * 15 / 10);   // 60 毫秒一帧是 20 多帧，不到 30 毫秒一帧的三分之二
    // 关掉之后又有沙落地：重新放
    CHECK(f.update(50, 30) > 0 && f.playing());
    f.reset();
    CHECK(!f.playing() && f.update(0, 30) == 0);        // 归零
}
```

`main()` 里 `test_sand_fall_speed();` 前面加 `test_sand_landed_count();`、`test_sand_sound_level();`。

**Step 2：运行，确认失败**

运行：`firmware/test/run_host_tests.sh`
预期：编译不过，`file not found`（`core/sand_sound.h` 还没有）。把它建出来之后是 `no member named 'landedCount'`。

**Step 3：实现**

`core/sand_sound.h`：

```cpp
#pragma once
#include <algorithm>
#include <cstdint>

// 沙子的声音该多响。跟着每一帧落地的沙粒数走：落地的越多越响；没有沙落地了就慢慢淡下去，
// 一点声音都没有了再把这一路关掉。只管算，不碰扬声器：放声音在 apps/sand.cpp。
// 设计在 docs/plans/2026-12-03-sand-sound-design.md
namespace sand {

struct SoundParams {
    int full = 120;         // 一帧里有这么多粒沙落地，就是最响（整层沙砸到底时一帧二三百粒，慢慢流的时候几十粒）
    int ceiling = 150;      // 这一路音量的上限（0 到 255）。实际增益是主音量的平方乘它
    float riseMs = 15.0f;   // 响度往上走的时间常数（毫秒）：沙一落地就响
    float fallMs = 150.0f;  // 响度往下走的时间常数（毫秒）：落地稀了不会一顿一顿的
    float stopMs = 500.0f;  // 响度到了 0 之后过这么久，把这一路关掉
};

class SoundLevel {
public:
    SoundParams p;

    // 归零：进小程序的时候调。不放，也不响
    void reset() {
        level_ = 0.0f;
        quietMs_ = 0.0f;
        playing_ = false;
    }

    // 每帧调一次。landed：这一帧落地的沙粒数；frameMs：这一帧有多久。返回这一路的音量（0 到 255）。
    // 读不到传感器、这一帧没走物理的，也要调（landed 给 0），响度才会淡下去
    uint8_t update(int landed, float frameMs) {
        const float target = std::min(1.0f, static_cast<float>(std::max(landed, 0)) / static_cast<float>(std::max(p.full, 1)));
        const float ms = std::min(std::max(frameMs, 1.0f), 200.0f);   // 主循环卡住的那一帧别算进去太多
        const float tau = target > level_ ? p.riseMs : p.fallMs;
        level_ += (target - level_) * (ms / (ms + tau));
        if (target == 0.0f && level_ < 0.01f) level_ = 0.0f;           // 免得尾巴上永远剩一点点
        if (level_ > 0.0f) {
            quietMs_ = 0.0f;
            playing_ = true;
        } else if (playing_) {
            quietMs_ += ms;
            if (quietMs_ >= p.stopMs) playing_ = false;
        }
        return static_cast<uint8_t>(level_ * static_cast<float>(p.ceiling) + 0.5f);
    }

    // 这一路该不该在放。由假变真的时候开始放，由真变假的时候停掉
    bool playing() const { return playing_; }
    // 现在的响度，0 到 1
    float level() const { return level_; }

private:
    float level_ = 0.0f;     // 平滑之后的响度，0 到 1
    float quietMs_ = 0.0f;   // 响度到了 0 之后过了多久
    bool playing_ = false;
};

}  // namespace sand
```

`core/sand.h`：

- 公开成员里 `long landLooks` 后面加：

  ```cpp
      int landedCount = 0;                           // 这一帧里落地的沙粒数（在空中的沙停下来的几次）。给声音用的，每帧开头归零
  ```

- `frame()` 的第一行（`if (std::sqrt(gx * gx + gy * gy) < 0.3f)` 之前）加 `landedCount = 0;`。
- `fly()` 里两处 `if (land(g, index, …)) {` 成功的分支里加 `++landedCount;`：`!went` 那一支的 `++moved;` 后面，和 `went` 那一支的开头。平放时 `landAll` 走的不是 `fly`，不计数。

**Step 4：运行，确认通过**

运行：`firmware/test/run_host_tests.sh`，预期全过。帧数的门槛（40 多帧、60 毫秒时 20 多帧）和量出来的对不上就先打出来看，别硬改。

**Step 5：Commit** `feat(firmware): 沙子落地的计数和响度的映射`

**实做记录**（2026-12-03）：

- 「落地越多越响」头一回写成拿 120 和 400 比：120 已经是上限了，当然不再涨。改成比到 `full` 为止、再多也不涨。
- 变异测试头一回有两处没抓到，都是测试没想到的情形，补上了：「挪出去一格、被下一格挡住」那种停下也要计数（只测从顶上掉到屏幕底的话，走的是另一种停下）；重新放之后再淡下去，也要过半秒才关；归零要在正响着的时候查。
- 变异脚本改成能改别的文件（`(文件名, 改坏函数)`）。整套 77 处抓到 67 处，新加的 10 处都抓到。

---

### Task 3：小程序里放出来，先在真机上量（不用用户）

**Files:**
- Modify: `firmware/zz_stick/src/apps/sand.cpp`

**Step 1：接上声音**

`sand.cpp` 的 `#include` 里加：

```cpp
#include "../assets/sand_wav.h"
#include "../core/sand_sound.h"
```

文件开头「内存」那段后面加一段说明：

```cpp
// 声音：一段能无缝循环的沙沙声（assets/sand_wav.h，tools/make_sand_sound.py 生成）在扬声器的第 7 路上循环放，
// 每帧按这一帧落地的沙粒数调这一路的音量（core/sand_sound.h），静下来半秒就停。在空中的沙不出声，落到底才响
```

匿名名字空间里，`g_longestAir` 后面加：

```cpp
constexpr uint8_t kSoundChannel = 7;         // 沙子的声音独占扬声器的一路。库一共 8 路（0 到 7）；
                                            // 自动挑通道的声音（提示音、木鱼声）从 7 往下找空路，会落到别的路上
sand::SoundLevel g_sound;
uint32_t g_prevTick = 0;         // 上一次走物理帧是什么时候：算这一帧有多久
```

`enter()` 开头加 `g_sound.reset();` 和 `g_prevTick = 0;`。`exit()` 改成：

```cpp
// 退出去：把沙子和它的数组全放掉，内部内存留给别的小程序；把声音这一路停掉
void exit() {
    M5.Speaker.stop(kSoundChannel);
    g_sand = sand_screen::SandField(sand_screen::kCols, sand_screen::kRows);
    Serial.printf("sand: released free=%u\n", ESP.getFreeHeap());
}
```

匿名名字空间的 `}  // namespace` 后面加：

```cpp
// 这一路的音量跟着这一帧落地的沙粒数走；该放就开始放，该停就停。每帧调一次。
// 不放在匿名名字空间里：主程序里的临时诊断要调它，和小程序走同一条路
void sandSoundTick(uint32_t now, int landed) {
    const float frameMs = g_prevTick ? static_cast<float>(now - g_prevTick) : 30.0f;
    g_prevTick = now;
    const bool wasPlaying = g_sound.playing();
    const uint8_t volume = g_sound.update(landed, frameMs);
    if (g_sound.playing()) {
        M5.Speaker.setChannelVolume(kSoundChannel, volume);
        if (!wasPlaying) M5.Speaker.playWav(kSandA, kSandALen, 0, kSoundChannel);   // 重复次数给 0：一直循环
    } else if (wasPlaying) {
        M5.Speaker.stop(kSoundChannel);        // 静了一阵了，把这一路停掉，后台不用再白 mix 一路静音
    }
}
```

（试听版定下来之前先放音色 A；Task 5 换成选中的。）

`tick()` 里读传感器那一段改成：

```cpp
    float ax = 0, ay = 0, az = 0;
    bool stepped = false;
    if (M5.Imu.getAccelData(&ax, &ay, &az)) {
        g_tilt.update(ax, ay);
        g_sand.frame(g_tilt.gx, g_tilt.gy, g_tilt.kick);
        stepped = true;
    }
    sand_screen::drawChanges(g_sand);
    // 没走物理的那一帧按「没有沙落地」算，声音才会淡下去
    sandSoundTick(now, stepped ? g_sand.landedCount : 0);
```

**Step 2：诊断，上真机量**

干净的主程序另存成 `/tmp/zz-sand-preview/zz_stick.ino.clean` 之后，照 `/tmp/zz-sand-preview/zz_stick.ino.diag-speed` 加诊断（开机 3 秒后自动跑），另存 `/tmp/zz-sand-preview/zz_stick.ino.diag-sound`。和那份不一样的地方：

- 主程序里声明 `void sandSoundTick(uint32_t now, int landed);`。
- 每一段（落下、颠倒、转向、六种晃法、晃后放下）各跑两遍：先 `sound = false`（不调 `sandSoundTick`），再 `sound = true`。`field->p.flySpeed` 是默认的 2，不用设。
- 每一帧 `field->frame(...)` 之后，`sound` 为真时调 `sandSoundTick(millis(), field->landedCount)`。
- 每段打一行：物理最慢、忙的帧的物理平均、一帧最慢、停稳在第几帧；`sound` 为真的那遍再多打「在放声音的帧数、`isPlaying(7)` 为真的帧数、音量最大是多少」。

烧录和监听 420 秒放同一个后台任务（先停 `baj8swtmy`）。

**Step 3：读数，判断**

- `isPlaying(7)` 为真的帧数应和响的那些帧对得上；停稳之后过半秒变假。
- 加了声音之后每段的物理平均、最慢的一帧，和没加的那一遍比，差在两成以内就算没拖慢；差得多，先查是不是 `playWav`、`stop` 在主循环里等了（串口里那一段的「一帧最慢」会大），再往下做。
- 把两遍的数记进设计文档的「验证」里。

**Step 4：还原主程序**（确认诊断版另存了），`git diff --stat -- firmware/zz_stick/zz_stick.ino` 应当是空的。

**Step 5：Commit** `feat(firmware): 沙子小程序放出沙沙声`

**实做记录**（2026-12-03）：

- 诊断版另存在 `/tmp/zz-sand-preview/zz_stick.ino.diag-sound`。写它的时候踩了一个 Arduino 的坑：`.ino` 里不能把自定义的类型写进函数的参数，Arduino 会把函数的声明自动挪到文件顶上、排在类型定义前面，编译不过；统计用的数放在全局变量里。
- `sand.cpp` 里 `tick` 在匿名名字空间里，调的 `sandSoundTick` 定义在后面，要先声明一句。
- 量出来的数在设计文档的「验证」里：加声音前后每帧的耗时差都在 4% 以内。
- 量的时候看出来一个问题并当场改了：`full` 原来是 120，真机上一响起来每一帧都顶到上限，只有「响」和「不响」两档。在 Mac 上量了每帧落地的沙粒数（洒下来中位 190、最大 430；流动 270 到 1000；只斜 5 度也两百多），改成 400，测试加了「一帧 190 粒响到一半上下、430 粒到头、三粒很轻」。

---

### Task 4：试听版给用户挑（需要用户）

**Step 1：加试听的代码**（临时的，不提交；写一个 `/tmp/zz-sand-sound/trial_patch.py`，`apply`、`remove` 两个动作，照 `/tmp/zz-sand-speed/trial_patch.py` 的样子；`remove` 之后 `git diff` 里不该再有「试听版」）：

- `sand_screen.h`、`sand_screen.cpp`：屏幕左上角的一行字（`setLabel`，存一份拷贝；每次推屏之前画到画布上），和上次试速版一样。
- `sand.cpp`：

  ```cpp
  // ---- 试听版（临时的）：按 K1 在 9 个组合里轮着换：音色 A、B、C × 音量 轻、中、响。用户挑好之后删 ----
  const uint8_t* kSounds[] = {kSandA, kSandB, kSandC};
  const unsigned int kSoundLens[] = {kSandALen, kSandBLen, kSoundCLen};
  const char* kSoundNames = "ABC";
  constexpr int kCeilings[] = {90, 150, 220};
  int g_combo = 0;              // 0 到 8：音色是它除以 3，音量是它除以 3 的余数

  void key1(bool down) {
      if (!down) return;
      g_combo = (g_combo + 1) % 9;
      enter();                  // 重新洒一屏沙，马上能听到
      Serial.printf("sand: sound=%c%d ceiling=%d\n", kSoundNames[g_combo / 3], g_combo % 3 + 1, kCeilings[g_combo % 3]);
  }
  ```

  `enter()` 里设 `g_sound.p.ceiling = kCeilings[g_combo % 3];`，标签写成 `A1` 这样的（音色 + 音量档）；`sandSoundTick` 里 `playWav(kSounds[g_combo / 3], kSoundLens[g_combo / 3], 0, kSoundChannel)`。`App sandApp` 的 `onKey1` 填 `key1`。

**Step 2：主机测试、编译、烧录**（停监听；烧录和 12 小时监听放同一个后台任务）。

**Step 3：请用户试。** 进沙子小程序，按 K1 把 9 个组合都听一遍（每次换了都会重新洒一屏沙），挑一个，比如「B2」。也说一声有没有觉得吵、断音、卡。用户说之前不动手。

**Step 4：读串口**，按 `sand: sound=` 分段，看每个组合下流动时的帧率和最忙的一帧，和加声音之前（每秒 19 帧上下、最忙 97 毫秒）比。

**实做记录**（2026-12-04、12-05）：加试听代码、撤掉用的是 `/tmp/zz-sand-sound/trial_patch.py`。试听版 12-04 凌晨烧的，用户第二天听完说「A1最好」。
Step 4 没做到：监听 12 小时到了时间停了，我在消息里说要把监听重新挂上，实际没挂，用户试听那一段的串口一个字都没读到。

---

### Task 5：定死，收尾

**Step 1：只留选中的声音。** `/usr/bin/python3 firmware/tools/make_sand_sound.py --variants <选中的>`，数组名变成 `kSand<X>`；`sand.cpp` 里用它，`g_sound.p.ceiling` 的默认值改成选中的那一档（`SoundParams::ceiling`，注释里写明是用户挑的）。删掉试听的代码（三个文件），`git diff` 里不该再有「试听版」。

**Step 2：测试跟着改。** `test_sand_wav` 只查留下的那一段；`checkSandWav` 留着。主机测试全过。

**Step 3：变异测试。** `mutate_sand.py` 里每个改坏项加上「改哪个文件」：原来那些都是 `core/sand.h`，新的有几处改 `core/sand_sound.h`（`run` 里把那个文件写到 `mut/<名字>/core/` 下，编译的 `-I` 不变）。加：

```python
    "nolanded": sub("            if (land(g, index, cpx, cpy)) {\n", "            if (land(g, index, cpx, cpy) {\n                g.landedCount = 0;\n"),
    ("sand_sound.h", "snd_nofade": sub("const float tau = target > level_ ? p.riseMs : p.fallMs;", "const float tau = p.riseMs;")),
    ("sand_sound.h", "snd_nostop": sub("            if (quietMs_ >= p.stopMs) playing_ = false;\n", "")),
    ("sand_sound.h", "snd_nocap": sub("std::min(1.0f, static_cast<float>(std::max(landed, 0)) / static_cast<float>(std::max(p.full, 1)))", "static_cast<float>(std::max(landed, 0)) / static_cast<float>(std::max(p.full, 1))")),
    ("sand_sound.h", "snd_never": sub("            playing_ = true;\n", "")),
    ("sand_sound.h", "snd_noreset": sub("        level_ = 0.0f;\n        quietMs_ = 0.0f;\n        playing_ = false;\n", "")),
```

（`nolanded` 写成把两处计数都去掉的样子，照 `fly` 里的文字对锚点。）跑整套，没抓到的逐个弄清原因。

**Step 4：文档。** 设计文档加「选定」和真机上的数；这份计划每个任务后面补「实做记录」；主计划 Task 14 末尾那句「复验之后又改的一处」后面加一句指向这两份文档；`sand.cpp` 开头「声音」那段的数。

**Step 5：烧最终版、请用户复验。** 主机测试全过、编译、停监听、烧录和 12 小时监听放同一个后台任务。请用户听：进小程序洒下来、颠倒、倾斜、晃一晃；按 K2 切到电子木鱼敲几下（木鱼声正常），再切回来（沙子的声音正常）；按 K1 没反应、屏幕上没有字。读串口。

**Step 6：Commit** `feat(firmware): 沙子定下沙沙声的音色和音量`

之后回到主计划的 Task 15。

**实做记录**（2026-12-05）：

- 素材只留音色 A，数组名改成 `kSandWav`（脚本只出一种音色时叫这个名字）。`ceiling` 写成 90。
- 上限从 150 改成 90 之后，「三两粒落地头一帧音量大于 0」那条断言因为舍入变成 0 了：改成 40 粒。原来靠它抓的「起音不快」（`snd_fade_fast`）跟着漏了，另加一条「整层砸下去头一帧就响到一半以上」把它抓住。
- 整套变异测试 77 处抓到 67 处，没抓到的 10 处都是以前弄清过的。
- 最终版 12-05 16:29 烧的，这次监听和烧录放在同一个后台任务里，确认读到了心跳才请用户听。用户说「挺好的，没问题」。串口 49 秒：流动时每秒 20 帧上下（11 到 30），最忙的一帧 91 毫秒，停着时每秒 28 帧，没有重启和报错。
