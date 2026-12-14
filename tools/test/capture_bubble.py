#!/usr/bin/env python3
"""T-280 视觉核对：气泡独立成窗后，宠物与气泡的实际距离。

为什么需要这个脚本（用户 2026-12-14 附截图指出「消息提醒和宠物本身距离很远」）：
  E26 断言的是"气泡是独立顶层窗口 / 不遮挡 / gap ≤ 12px"，这些**都不覆盖**
  "看起来对不对"。而 T-280 的起因正是一张截图——用户看到的不是数字，
  是"中间隔了一大片空白"。所以必须有一张真图能让人一眼确认：宠物和气泡贴着。

  典型只有真图能发现的缺陷：
    · 气泡窗口比气泡内容高（残留预留区）→ 图上看气泡下方有透明空白，
      但 gapToPet 读的是窗口几何，**数字上仍然是对的**；
    · 气泡尾巴没对准宠物中心（水平偏移）；
    · 气泡翻到上方时尾巴指向反了（视觉上像"飘在空中"）。

做法：启动 → 经命令通道造一条 +800ms 的待办 → 等提醒气泡出现 →
     分别 PrintWindow 抓宠物窗与气泡窗 → 按各自的屏幕坐标拼成一张 →
     另存一张"只有宠物窗"的图，用来核对宠物本体没有被裁切。

  为什么拼图而不是分别存两张：看图的人要先在脑内对齐，而"两者相距多远"
  恰恰是本任务要修的东西，必须能在同一张图里看出来。

用法：python tools/test/capture_bubble.py
产物：docs/design/screenshots/T-280-bubble-near-pet.png（合成图）
      docs/design/screenshots/T-280-pet-only.png（宠物窗单张）
"""
import os
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "test"))
from capture_manual import grab_by_hwnd     # noqa: E402
from capture_ui import EXE, stop_app        # noqa: E402
from e2e_test import ipc                    # noqa: E402

OUT_DIR = os.path.join(ROOT, "docs", "design", "screenshots")

# 合成图两侧留白：不裁剪，直接用两窗并集，再补一圈边距，避免气泡贴图边。
PAD = 8


def read_png(path):
    """读回 grab_by_hwnd 写出的 PNG（8bit RGB 无滤波），返回 (w, h, rows)。"""
    import struct
    import zlib

    with open(path, "rb") as f:
        data = f.read()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", "不是 PNG"

    pos = 8
    w = h = None
    idat = bytearray()
    while pos < len(data):
        ln = struct.unpack(">I", data[pos:pos + 4])[0]
        tag = data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + ln]
        pos += 12 + ln
        if tag == b"IHDR":
            w, h, depth, ctype = struct.unpack(">IIBB", body[:10])
            assert depth == 8 and ctype == 2, f"只支持 8bit RGB，实际 depth={depth} ctype={ctype}"
        elif tag == b"IDAT":
            idat.extend(body)
        elif tag == b"IEND":
            break

    raw = zlib.decompress(bytes(idat))
    stride = w * 3
    rows = []
    prev = bytearray(stride)
    i = 0
    for _ in range(h):
        ft = raw[i]
        i += 1
        cur = bytearray(raw[i:i + stride])
        i += stride
        # grab_by_hwnd 只用 filter 0（每行前置一个 0），这里仍按规范处理 1~4，
        # 免得以后有人改写入端而这里静默读错。
        if ft == 1:
            for x in range(1, stride):
                cur[x] = (cur[x] + cur[x - 1]) & 0xFF
        elif ft == 2:
            for x in range(stride):
                cur[x] = (cur[x] + prev[x]) & 0xFF
        elif ft == 3:
            for x in range(stride):
                left = cur[x - 1] if x >= 3 else 0
                cur[x] = (cur[x] + ((left + prev[x]) >> 1)) & 0xFF
        elif ft == 4:
            for x in range(stride):
                a = cur[x - 3] if x >= 3 else 0
                b = prev[x]
                c = prev[x - 3] if x >= 3 else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                cur[x] = (cur[x] + pr) & 0xFF
        rows.append(cur)
        prev = cur
    return w, h, rows


def write_png(path, w, h, rows):
    import struct
    import zlib

    raw = bytearray()
    for r in rows:
        raw.append(0)
        raw.extend(r)

    def chunk(tag, data):
        return (struct.pack(">I", len(data)) + tag + data
                + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF))

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(raw), 6))
    png += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def main():
    stop_app()
    time.sleep(0.6)

    proc = subprocess.Popen([EXE])
    try:
        time.sleep(2.2)   # 等窗口就绪 + 首帧渲染

        st = ipc("status")["status"]
        pet_geo = st["window"]["geometry"]
        pet_hwnd = st["window"]["hwnd"]
        print(f"宠物窗 hwnd={pet_hwnd} geometry={pet_geo}")

        # 造一条会到点的待办：提醒气泡是三个气泡里最宽的一种，
        # 拿它验间距最有代表性（用户截图里显示的正是待办提醒）。
        reply = ipc("todo-add T-280 视觉核对 | +800")
        pid = reply.get("id")
        print(f"todo-add id={pid}")

        # 等提醒气泡真的出现（statusJson.bubble.visible 且宽度 > 0）
        bub_geo = None
        bub_hwnd = None
        for _ in range(40):
            time.sleep(0.15)
            s = ipc("status")["status"]
            b = s.get("bubble", {})
            if b.get("visible") and b.get("geometry", {}).get("width", 0) > 0:
                bub_geo = b["geometry"]
                bub_hwnd = b.get("hwnd")
                print(f"气泡窗 hwnd={bub_hwnd} geometry={bub_geo} gap={b.get('gapToPet')}")
                break
        if not bub_geo:
            print("❌ 气泡始终没显示，无法出图")
            return 1

        # 单张宠物窗
        pet_only = os.path.join(OUT_DIR, "T-280-pet-only.png")
        if not grab_by_hwnd(pet_hwnd, pet_only):
            print("❌ 抓宠物窗失败")
            return 1
        print(f"✅ {pet_only}")

        # 分别抓两张，再按屏幕坐标拼
        tmp_pet = os.path.join(OUT_DIR, "_tmp_pet.png")
        tmp_bub = os.path.join(OUT_DIR, "_tmp_bub.png")
        if not grab_by_hwnd(pet_hwnd, tmp_pet) or not grab_by_hwnd(bub_hwnd, tmp_bub):
            print("❌ 抓窗口失败（气泡）")
            return 1

        pw, ph, pet_rows = read_png(tmp_pet)
        bw, bh, bub_rows = read_png(tmp_bub)

        # 并集（屏幕坐标）：宠物窗通常在上，气泡在下
        left = min(pet_geo["x"], bub_geo["x"])
        top = min(pet_geo["y"], bub_geo["y"])
        right = max(pet_geo["x"] + pet_geo["width"], bub_geo["x"] + bub_geo["width"])
        bottom = max(pet_geo["y"] + pet_geo["height"], bub_geo["y"] + bub_geo["height"])

        W = right - left + PAD * 2
        H = bottom - top + PAD * 2
        canvas = [bytearray(b"\x00" * (W * 3)) for _ in range(H)]

        def blit(rows, w, h, ox, oy):
            for y in range(h):
                ty = oy + y
                if not (0 <= ty < H):
                    continue
                src = rows[y]
                dst = canvas[ty]
                for x in range(w):
                    tx = ox + x
                    if not (0 <= tx < W):
                        continue
                    r, g, b = src[x * 3:x * 3 + 3]
                    # PrintWindow 对透明窗口给出的背景是黑色。
                    # 这里把接近纯黑的像素当作透明（本产品气泡/宠物都不含纯黑，
                    # 最深的围巾是 #2F4B7C 一类），使合成图能看清"实际间距"，
                    # 而不是被一块黑色矩形遮住而误判成"贴着"。
                    if r < 8 and g < 8 and b < 8:
                        continue
                    dst[tx * 3:tx * 3 + 3] = bytes((r, g, b))

        blit(pet_rows, pw, ph, pet_geo["x"] - left + PAD, pet_geo["y"] - top + PAD)
        blit(bub_rows, bw, bh, bub_geo["x"] - left + PAD, bub_geo["y"] - top + PAD)

        out = os.path.join(OUT_DIR, "T-280-bubble-near-pet.png")
        write_png(out, W, H, canvas)
        print(f"✅ {out}  ({W}x{H})")

        gap = bub_geo["y"] - (pet_geo["y"] + pet_geo["height"])
        if pet_geo["y"] > bub_geo["y"]:
            gap = pet_geo["y"] - (bub_geo["y"] + bub_geo["height"])
        print(f"实测间距 = {gap}px（期望 4~12，含尾巴视觉重叠）")

        ipc("todo-remove " + str(pid))
        for f in (tmp_pet, tmp_bub):
            try:
                os.remove(f)
            except OSError:
                pass
        return 0
    finally:
        stop_app()


if __name__ == "__main__":
    sys.exit(main())