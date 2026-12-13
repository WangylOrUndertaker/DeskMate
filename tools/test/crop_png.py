#!/usr/bin/env python3
"""裁剪并放大 PNG 的局部，用于真机截图核对细节。

为什么手写：本项目不允许为截图核对引入 PIL 依赖（安装包瘦身白名单思路一致），
PNG 解码只需 zlib + 反滤波，80 行够了。

用法：
    python tools/test/crop_png.py <in.png> <out.png> <x> <y> <w> <h> [scale]
"""
import struct
import sys
import zlib


def decode(path):
    d = open(path, "rb").read()
    pos, w, h, idat = 8, 0, 0, b""
    while pos < len(d):
        ln = struct.unpack(">I", d[pos:pos + 4])[0]
        tag = d[pos + 4:pos + 8]
        data = d[pos + 8:pos + 8 + ln]
        pos += 12 + ln
        if tag == b"IHDR":
            w, h = struct.unpack(">II", data[:8])
            bitdepth, colortype = data[8], data[9]
            assert bitdepth == 8 and colortype == 2, "只支持 8bit RGB"
        elif tag == b"IDAT":
            idat += data
    raw = zlib.decompress(idat)
    stride = w * 3
    out = bytearray()
    prev = bytearray(stride)
    i = 0
    for _ in range(h):
        f = raw[i]
        i += 1
        line = bytearray(raw[i:i + stride])
        i += stride
        if f == 1:
            for x in range(3, stride):
                line[x] = (line[x] + line[x - 3]) & 0xFF
        elif f == 2:
            for x in range(stride):
                line[x] = (line[x] + prev[x]) & 0xFF
        elif f == 3:
            for x in range(stride):
                a = line[x - 3] if x >= 3 else 0
                line[x] = (line[x] + ((a + prev[x]) >> 1)) & 0xFF
        elif f == 4:
            for x in range(stride):
                a = line[x - 3] if x >= 3 else 0
                b = prev[x]
                c = prev[x - 3] if x >= 3 else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[x] = (line[x] + pr) & 0xFF
        out += line
        prev = line
    return w, h, out


def encode(path, w, h, rgb):
    def chunk(tag, data):
        return (struct.pack(">I", len(data)) + tag + data
                + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF))

    raw = bytearray()
    for y in range(h):
        raw.append(0)
        raw += rgb[y * w * 3:(y + 1) * w * 3]
    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(raw), 6))
    png += chunk(b"IEND", b"")
    open(path, "wb").write(png)


def main():
    # 本脚本**全部是位置参数**，一个开关都不支持。所以任何 `-` 开头的参数
    # 都是笔误——必须报错，不能当成文件名（T-266 / D-48：`--quiet` 曾被
    # 当成根目录，报出"找不到 QML 目录"这种看起来像产品缺陷的错误）。
    for a in sys.argv[1:]:
        if a.startswith("-"):
            print("❌ 本脚本不接受开关：%s" % a)
            print("   用法：python tools/test/crop_png.py <源png> <目标png> x y w h [放大倍数]")
            return 3
    if len(sys.argv) < 7:
        print(__doc__)
        return 1
    src, dst = sys.argv[1], sys.argv[2]
    x0, y0, cw, ch = (int(v) for v in sys.argv[3:7])
    scale = int(sys.argv[7]) if len(sys.argv) > 7 else 4
    w, h, buf = decode(src)
    x0 = max(0, min(x0, w - 1))
    y0 = max(0, min(y0, h - 1))
    cw = min(cw, w - x0)
    ch = min(ch, h - y0)
    ow, oh = cw * scale, ch * scale
    out = bytearray(ow * oh * 3)
    for oy in range(oh):
        sy = y0 + oy // scale
        for ox in range(ow):
            sx = x0 + ox // scale
            so = (sy * w + sx) * 3
            do = (oy * ow + ox) * 3
            out[do:do + 3] = buf[so:so + 3]
    encode(dst, ow, oh, out)
    print("已裁剪 %dx%d → %dx%d（放大 %dx）：%s" % (cw, ch, ow, oh, scale, dst))
    return 0


if __name__ == "__main__":
    sys.exit(main())