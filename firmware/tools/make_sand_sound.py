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
# 小喇叭上的听感和 Mac 上不一样，以设备上为准。2026-12-04 用户在设备上把九个组合（三种音色 × 轻、中、响）都听了，
# 挑了 A 最轻的一档。所以默认只出 A，数组叫 kSandWav；要再试听别的就 --variants A,B,C，数组叫 kSandA、kSandB、kSandC。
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
    parser.add_argument("--variants", default="A", help="要哪几种音色，逗号隔开（A、B、C）；只出一种时数组叫 kSandWav")
    parser.add_argument("--out", default=DEFAULT_OUT, help="输出的头文件路径")
    parser.add_argument("--no-wav", action="store_true", help="不另存 WAV")
    args = parser.parse_args()
    keys = [k.strip().upper() for k in args.variants.split(",") if k.strip()]
    chunks = []
    for key in keys:
        what, hp, hp_times, lp, lp_times, crackle = VARIANTS[key]
        data = wav_bytes(synth(hp, hp_times, lp, lp_times, crackle), RATE)
        name = "kSandWav" if len(keys) == 1 else f"kSand{key}"
        chunks.append((name, f"音色 {key} {what}（高通 {hp:.0f}Hz、低通 {lp:.0f}Hz）", data))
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
