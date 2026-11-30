#!/opt/anaconda3/bin/python3
# 生成 12 像素点阵字库：zz_stick/src/assets/font_cn_12.h
# 用法: /opt/anaconda3/bin/python3 tools/make_font.py [字体文件] [--preview 输出的png]
# 不给字体文件时按顺序找：tools/fonts/ 下的 Fusion Pixel 12px 等宽，找不到再用系统的苹方（仅自用，不分发）
import argparse
import glob
import os
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))      # firmware/tools
ROOT = os.path.dirname(HERE)                           # firmware/
OUT = os.path.join(ROOT, "zz_stick", "src", "assets", "font_cn_12.h")
SIZE = 12                                              # 汉字 12×12
HALF = 6                                               # ASCII 用左边的 6 列
# GB2312 之外、但管家回复里常见的符号。字体里没有的会自动剔除
EXTRA = "–•←↑→↓✓✗〇€™µ↔↕⌘⌥⇧⌃⇥⎋⌫⏎⚠☐☑☒✔✘㎡"
NOTDEF = chr(0x0378)                             # 没有分配的码点：字体拿它画出来的就是“缺字方框”
PREVIEW = ("你好，管家。汇报项目！？；“”‘’（）", "《》【】…—·–•〇℃ ±×÷ 0123456789 ABCxyz abcxyz",
           "～`!@#$%^&*()-_=+[]{};:'\",.<>/?\\|", "←↑→↓↔⌘⌥⇧⚠✓✗",
           "的一是了我不人在他有这个上们来到时大地为子中你说生国年着就那和要她出也得里后自以会家可下而过天去能对小多然于心学么之都好看起发当没成只如事把还用第样道想作种开美总从无情己面最女但现前些所同日手又行意动方期它头经长儿回位分爱老因很给名法间斯知世什两次使身者被高已亲其进此话常与活正感")


def charset():
    chars = [chr(c) for c in range(0x20, 0x7F)]        # ASCII
    for a in range(0xA1, 0xF8):                        # GB2312：1–9 区的符号（含中文标点）和 16–87 区的一二级汉字
        for b in range(0xA1, 0xFF):
            try:
                got = [bytes([a, b]).decode("gb2312")]
            except UnicodeDecodeError:
                continue
            try:                                       # 间隔号、破折号在 GBK 里译成输入法实际打出的那两个字，也收进来
                other = bytes([a, b]).decode("gbk")
                if other != got[0]:
                    got.append(other)
            except UnicodeDecodeError:
                pass
            chars += got
    chars += list(EXTRA)
    return sorted(set(chars))


def find_font(given):
    if given:
        return given
    pattern = os.path.join(ROOT, "..", "tools", "fonts", "**", "fusion-pixel-12px-monospaced-zh_hans.ttf")
    found = sorted(glob.glob(pattern, recursive=True))
    # 苹方在新系统里是按需下载的资源，放在带哈希的目录下，所以也用 glob 找
    for fallback in ("/System/Library/Fonts/PingFang.ttc",
                     "/System/Library/AssetsV2/*/AssetData/PingFang.ttc",
                     "/System/Library/Fonts/Hiragino Sans GB.ttc"):
        found += sorted(glob.glob(fallback))
    return found[0]


def draw_char(font, ch, ox, oy):
    """把一个字画到图上，图的宽度就是它在屏幕上占的列数。第二个返回值表示字被压窄过"""
    tw = HALF if ord(ch) < 0x80 else SIZE              # ASCII 占 6 列，其余占 12 列
    w = max(tw, font.getbbox(ch)[2] + ox)              # 先画到够宽的画布上
    img = Image.new("L", (w, SIZE), 0)
    ImageDraw.Draw(img).text((ox, oy), ch, font=font, fill=255)
    if w == tw:
        return img, False
    return img.resize((tw, SIZE), Image.Resampling.LANCZOS), True   # 比例字体的字符比格子还宽：压进去


def pack(img):
    """图转成 18 字节：12 行，每行 12 位连续存放，高位在左"""
    acc, nbits, bits = 0, 0, bytearray()
    for row in range(SIZE):
        v = 0
        for col in range(img.width):
            if img.getpixel((col, row)) >= 128:
                v |= 0x800 >> col
        acc, nbits = (acc << 12) | v, nbits + 12
        while nbits >= 8:
            nbits -= 8
            bits.append((acc >> nbits) & 0xFF)
    assert len(bits) == 18
    return bytes(bits)


def render(font, chars):
    """返回 (字符, 位图) 的列表，以及两份报告：被压窄的字符、字体里没有的字符"""
    # 以汉字“国”的实际字形框为准对齐：整张字表共用一个偏移，标点和 ASCII 才停在同一条基线上
    l, t, r, b = font.getbbox("国")
    ox, oy = (SIZE - (r - l)) // 2 - l, (SIZE - (b - t)) // 2 - t
    notdef = pack(draw_char(font, NOTDEF, ox, oy)[0])
    out, squeezed, blank = [], [], []
    for ch in chars:
        img, narrow = draw_char(font, ch, ox, oy)
        if narrow:
            squeezed.append(ch)
        box = img.getbbox()
        if img.width == SIZE and box and box[2] <= HALF:   # 半宽的符号（如 –）占的是 12 列：挪到正中
            moved = Image.new("L", (SIZE, SIZE), 0)
            moved.paste(img, ((SIZE - (box[2] - box[0])) // 2 - box[0], 0))
            img = moved
        bits = pack(img)
        if bits == notdef or (not any(bits) and not ch.isspace()):
            blank.append(ch)                              # 字体拿“缺字方框”或空白来应付：当作没有这个字
            continue
        out.append((ch, bits))
    return out, squeezed, blank


def emit(path, chars, bitmaps, desc):
    out = [
        "// 由 tools/make_font.py 生成，不要手改",
        "#pragma once",
        f"// 字体：{desc}",
        "// 收字：ASCII 32–126、GB2312 全部字符（含中文标点；间隔号、破折号两种写法都收）、GB2312 之外的常用符号；按码点升序",
        "// 位图：每字 18 字节，12 行，每行 12 位连续存放（每 3 字节是相邻两行，高位在左）；ASCII 只用左边 6 列",
        f"const uint16_t kFontCount = {len(chars)};          // 每字 12×12 = 18 字节，按码点升序",
        "const uint32_t kFontCodepoints[] = {",
    ]
    for i in range(0, len(chars), 16):
        out.append("  " + ", ".join(f"0x{ord(c):04X}" for c in chars[i:i + 16]) + ",")
    out.append("};")
    out.append("const uint8_t  kFontBitmaps[] = {")
    for bits in bitmaps:
        out.append("  " + ", ".join(f"0x{x:02X}" for x in bits) + ",")
    out.append("};")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "\n")


def preview(path, chars, bitmaps, lines, max_cols=240):
    # 从生成的位图（而不是字体）还原成放大图，用来核对格式和字形；按屏幕宽度折行，缺字画方框
    index = {c: i for i, c in enumerate(chars)}
    rows, row, cols = [], [], 0
    for line in lines:
        for ch in line:
            w = HALF if ord(ch) < 0x80 else SIZE
            if row and cols + w > max_cols:
                rows.append(row)
                row, cols = [], 0
            row.append(ch)
            cols += w
        if row:
            rows.append(row)
            row, cols = [], 0
    scale, pad = 4, 4
    images = []
    for row in rows:
        x = 0
        line_img = Image.new("L", (max_cols, SIZE), 0)
        for ch in row:
            i = index.get(ch)
            tw = HALF if ord(ch) < 0x80 else SIZE
            img = Image.new("L", (tw, SIZE), 0)
            px = img.load()
            if i is None:                               # 缺字：和固件一样画 12×12 的方框
                for k in range(SIZE):
                    for a, b in ((k, 0), (k, 11), (0, k), (11, k)):
                        if a < tw:
                            px[a, b] = 255
            else:
                g = bitmaps[i]
                for r in range(0, SIZE, 2):           # 每 3 字节是相邻两行
                    both = (g[r // 2 * 3] << 16) | (g[r // 2 * 3 + 1] << 8) | g[r // 2 * 3 + 2]
                    for half in range(2):
                        v = both >> 12 if half == 0 else both & 0xFFF
                        for col in range(tw):
                            if v & (0x800 >> col):
                                px[col, r + half] = 255
            line_img.paste(img, (x, 0))
            x += tw
        images.append(line_img)
    sheet = Image.new("L", (max_cols + pad * 2, (SIZE + pad) * len(images) + pad), 0)
    for k, img in enumerate(images):
        sheet.paste(img, (pad, pad + k * (SIZE + pad)))
    sheet = sheet.resize((sheet.width * scale, sheet.height * scale), Image.Resampling.NEAREST)
    sheet.save(path)


def main():
    parser = argparse.ArgumentParser(description="生成 12 像素点阵字库 font_cn_12.h")
    parser.add_argument("font", nargs="?", help="字体文件；不给就先找 Fusion Pixel 12px，再退到系统字体")
    parser.add_argument("--preview", metavar="PNG", help="把生成的点阵还原成放大图存到这个路径，用来核对字形")
    parser.add_argument("--out", help="输出路径，默认 zz_stick/src/assets/font_cn_12.h")
    args = parser.parse_args()
    path = find_font(args.font)
    font = ImageFont.truetype(path, SIZE)
    chars = charset()
    rendered, squeezed, blank = render(font, chars)
    chars = [c for c, _ in rendered]
    bitmaps = [b for _, b in rendered]
    out = args.out or OUT
    name = os.path.basename(path)
    desc = name if name.startswith("fusion-pixel") else name + "（苹果系统字体，仅自用，不分发）"
    emit(out, chars, bitmaps, desc)
    han = sum(1 for c in chars if 0x4E00 <= ord(c) <= 0x9FFF)
    print(f"字体：{path}")
    print(f"字形框“国”：{font.getbbox('国')}  度量：{font.getmetrics()}")
    print(f"收字 {len(chars)} 个（汉字 {han}），位图 {sum(len(b) for b in bitmaps)} 字节，写出 {out}（{os.path.getsize(out) // 1024}KB 源码）")
    if not name.startswith("fusion-pixel"):
        print("警告：没找到 Fusion Pixel，用的是苹果系统字体。这样的字库只能自用，不要提交或分发。")
        print("       像素字体在 https://github.com/TakWolf/fusion-pixel-font/releases ：")
        print("       下载 fusion-pixel-font-12px-monospaced-ttf-v<版本>.zip，解出 fusion-pixel-12px-monospaced-zh_hans.ttf")
        print("       放到 tools/fonts/ 下的任意一层目录里，再重新运行。")
    if squeezed:
        print(f"压进格子的字符 {len(squeezed)} 个：{''.join(squeezed[:40])}")
    if blank:
        missing_han = "".join(c for c in blank if 0x4E00 <= ord(c) <= 0x9FFF)
        missing_rest = "".join(c for c in blank if not 0x4E00 <= ord(c) <= 0x9FFF)
        print(f"字体里没有的字形 {len(blank)} 个，已剔除，显示时画方框")
        print(f"  汉字 {len(missing_han)} 个：{missing_han}")
        print(f"  符号 {len(missing_rest)} 个：{missing_rest}")
    if args.preview:
        preview(args.preview, chars, bitmaps, PREVIEW)
        print(f"预览图：{args.preview}")


if __name__ == "__main__":
    main()
