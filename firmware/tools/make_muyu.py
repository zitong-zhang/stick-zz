#!/opt/anaconda3/bin/python3
# 合成木鱼声，输出 zz_stick/src/assets/muyu_wav.h；另存一份 test/build/muyu.wav，可以先用 afplay 在 Mac 上听
# 用法: /opt/anaconda3/bin/python3 tools/make_muyu.py [选项]
# 每个选项对应一个音色参数。试听别的音色时用 --name、--out、--wav 指到别处，免得覆盖仓库里的那一份。
# 默认值是 2026-11-30 在设备上试听后定的：共鸣从 900Hz 降到 650Hz、尾音从 60 毫秒拉到 90 毫秒之后，
# 用户反馈的“太脆”没有了。设备上听不出低频敲击，太脆的话先降共鸣频率、拉长尾音。
import argparse
import math
import os
import random
import struct

HERE = os.path.dirname(os.path.abspath(__file__))       # firmware/tools
ROOT = os.path.dirname(HERE)                             # firmware/
DEFAULT_OUT = os.path.join(ROOT, "zz_stick", "src", "assets", "muyu_wav.h")
DEFAULT_WAV = os.path.join(ROOT, "test", "build", "muyu.wav")

OPTIONS = [
    ("rate", 16000, "采样率"),
    ("seconds", 0.25, "总时长（秒）"),
    ("knock_hz", 300.0, "低频敲击的频率"),
    ("knock_fade", 0.020, "低频敲击：这段时间里衰减到 5%（秒）"),
    ("knock_gain", 0.8, "低频敲击混合时的比例"),
    ("body_hz", 650.0, "木质共鸣的频率"),
    ("body_tau", 0.090, "木质共鸣：每过这段时间衰减到 37%（秒）"),
    ("body_gain", 1.0, "木质共鸣混合时的比例"),
    ("body2_hz", 0.0, "第二个共鸣的频率，0 表示不要"),
    ("body2_tau", 0.050, "第二个共鸣的衰减时间常数（秒）"),
    ("body2_gain", 0.0, "第二个共鸣混合时的比例"),
    ("click_seconds", 0.0015, "噪声瞬态的长度（秒）"),
    ("click_gain", 0.08, "噪声瞬态混合时的比例"),
    ("attack_seconds", 0.0003, "起音：所有成分在这段时间里从 0 升到满，去掉“咔”的那一下（秒）"),
    ("peak", 0.85, "最响的采样占满幅度的比例"),
]


def synth(p):
    """各个成分各自是一条包络乘正弦（噪声瞬态除外），相加后按峰值归一，返回 16 位采样"""
    samples = []
    rng = random.Random(7)                               # 固定种子，每次合成的结果一样
    for i in range(int(p["rate"] * p["seconds"])):
        t = i / p["rate"]
        rise = min(1.0, t / p["attack_seconds"]) if p["attack_seconds"] > 0 else 1.0
        knock = math.sin(2 * math.pi * p["knock_hz"] * t) * math.exp(-t / (p["knock_fade"] / 3))
        body = math.sin(2 * math.pi * p["body_hz"] * t) * math.exp(-t / p["body_tau"])
        body2 = (math.sin(2 * math.pi * p["body2_hz"] * t) * math.exp(-t / p["body2_tau"])
                 if p["body2_hz"] > 0 else 0.0)
        click = rng.uniform(-1, 1) * (1 - t / p["click_seconds"]) if t < p["click_seconds"] else 0.0
        mixed = p["knock_gain"] * knock + p["body_gain"] * body + p["body2_gain"] * body2 + p["click_gain"] * click
        samples.append(rise * mixed)
    tail = int(p["rate"] * 0.030)                     # 结尾 30 毫秒淡到 0：尾音还没衰完就被时长截断的话，会“嗒”一声
    for k in range(tail):
        samples[-1 - k] *= k / tail
    top = max(abs(s) for s in samples)
    return [round(s * p["peak"] * 32767 / top) for s in samples]


def wav_bytes(samples, rate):
    """标准的 44 字节文件头加 PCM 数据。M5.Speaker.playWav 认的是这种带头的 WAV"""
    pcm = struct.pack("<%dh" % len(samples), *samples)
    return (b"RIFF" + struct.pack("<I", 36 + len(pcm)) + b"WAVEfmt "
            + struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16)
            + b"data" + struct.pack("<I", len(pcm)) + pcm)


def describe(p):
    def hz(k, g):
        return f"{p[k]:.0f}Hz" if p[g] > 0 else "无"
    return (f"敲击 {hz('knock_hz', 'knock_gain')}（{p['knock_fade'] * 1000:.0f} 毫秒内衰减完）"
            f"  共鸣 {hz('body_hz', 'body_gain')}（时间常数 {p['body_tau'] * 1000:.0f} 毫秒）"
            f"  第二共鸣 {hz('body2_hz', 'body2_gain')}"
            f"  噪声 {p['click_seconds'] * 1000:.1f} 毫秒")


def emit(path, data, name, p):
    out = [
        "// 由 tools/make_muyu.py 生成，不要手改",
        "#pragma once",
        f"// 木鱼声：{p['rate']:.0f}Hz、16 位、单声道、{p['seconds']} 秒的 WAV，带 44 字节的文件头（playWav 要带头的数据）",
        f"// 音色：{describe(p)}",
        f"const uint8_t {name}[] = {{",
    ]
    for i in range(0, len(data), 16):
        out.append("  " + ", ".join(f"0x{x:02X}" for x in data[i:i + 16]) + ",")
    out += ["};", f"const unsigned int {name}Len = {len(data)};"]
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "\n")


def main():
    parser = argparse.ArgumentParser(description="合成木鱼声，生成 muyu_wav.h")
    parser.add_argument("--out", default=DEFAULT_OUT, help="输出的头文件路径")
    parser.add_argument("--wav", default=DEFAULT_WAV, help="另存一份 WAV 用来试听；给 --no-wav 就不存")
    parser.add_argument("--no-wav", action="store_true", help="不另存 WAV")
    parser.add_argument("--name", default="kMuyuWav", help="数组名，长度的变量名是它后面加 Len")
    for key, default, help_text in OPTIONS:
        parser.add_argument("--" + key.replace("_", "-"), type=type(default), default=default, help=f"{help_text}，默认 {default}")
    args = parser.parse_args()
    p = {key: getattr(args, key) for key, _, _ in OPTIONS}

    data = wav_bytes(synth(p), p["rate"])
    emit(args.out, data, args.name, p)
    if not args.no_wav:
        os.makedirs(os.path.dirname(args.wav), exist_ok=True)
        with open(args.wav, "wb") as f:
            f.write(data)

    print(f"{p['rate']:.0f}Hz 16 位单声道，{p['seconds']:.3f} 秒，{len(data)} 字节")
    print(f"  音色：{describe(p)}")
    print(f"  写出 {args.out}")
    if not args.no_wav:
        print(f"  试听：afplay {args.wav}")


if __name__ == "__main__":
    main()
