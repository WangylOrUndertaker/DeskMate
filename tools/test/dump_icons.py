#!/usr/bin/env python3
"""把托盘/窗口实际使用的 HICON 导出成 PNG，肉眼核对是不是品牌图（T-917）。

为什么需要它：`--selftest` 的 E2/E4/E21/E24 全都只能证明"图标对象存在、
尺寸对"，**证明不了图案是对的那一张**。历史上有过两次"断言全绿但图标是
系统默认图"的情况（T-287 托盘、T-917 窗口），都是靠看图才发现。

做法：找到 DeskMate 窗口 → 取它实际持有的 HICON（窗口图标 + 托盘 HICON）
→ 用 GDI 画到 DIB 上 → 写成 PNG（不引入 PIL，本项目没有图像库依赖）。

用法：python tools/test/dump_icons.py [输出目录]
"""
import ctypes
import os
import struct
import subprocess
import sys
import time
import zlib
from ctypes import wintypes

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
EXE = os.path.join(ROOT, "build-ninja", "bin", "DeskMate.exe")

user32 = ctypes.WinDLL("user32", use_last_error=True)
gdi32 = ctypes.WinDLL("gdi32", use_last_error=True)

WM_GETICON = 0x007F
ICON_BIG = 1
ICON_SMALL = 0
DIB_RGB_COLORS = 0


class BITMAPINFOHEADER(ctypes.Structure):
    _fields_ = [("biSize", wintypes.DWORD), ("biWidth", wintypes.LONG),
                ("biHeight", wintypes.LONG), ("biPlanes", wintypes.WORD),
                ("biBitCount", wintypes.WORD), ("biCompression", wintypes.DWORD),
                ("biSizeImage", wintypes.DWORD), ("biXPelsPerMeter", wintypes.LONG),
                ("biYPelsPerMeter", wintypes.LONG), ("biClrUsed", wintypes.DWORD),
                ("biClrImportant", wintypes.DWORD)]


class BITMAPINFO(ctypes.Structure):
    _fields_ = [("bmiHeader", BITMAPINFOHEADER), ("bmiColors", wintypes.DWORD * 3)]


def write_png(path, width, height, rgba_rows):
    """最小 PNG 编码：只支持 8 位 RGBA。"""
    raw = b"".join(b"\x00" + row for row in rgba_rows)

    def chunk(tag, data):
        c = tag + data
        return struct.pack(">I", len(data)) + c + struct.pack(">I", zlib.crc32(c) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9))
    png += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def hicon_to_rgba(hicon, size):
    """用 DrawIconEx 把 HICON 画到 32 位 DIB，返回自顶向下的 RGBA 行。"""
    hdc_screen = user32.GetDC(None)
    hdc = gdi32.CreateCompatibleDC(hdc_screen)

    bmi = BITMAPINFO()
    bmi.bmiHeader.biSize = ctypes.sizeof(BITMAPINFOHEADER)
    bmi.bmiHeader.biWidth = size
    bmi.bmiHeader.biHeight = -size          # 负值 = 自顶向下
    bmi.bmiHeader.biPlanes = 1
    bmi.bmiHeader.biBitCount = 32
    bmi.bmiHeader.biCompression = 0

    bits = ctypes.c_void_p()
    hbmp = gdi32.CreateDIBSection(hdc_screen, ctypes.byref(bmi), DIB_RGB_COLORS,
                                  ctypes.byref(bits), None, 0)
    old = gdi32.SelectObject(hdc, hbmp)

    # 先铺白底：图标本身带 alpha，直接画到未初始化的 DIB 上会看到黑块
    rect = wintypes.RECT(0, 0, size, size)
    brush = gdi32.CreateSolidBrush(0x00FFFFFF)
    user32.FillRect(hdc, ctypes.byref(rect), brush)
    gdi32.DeleteObject(brush)

    user32.DrawIconEx(hdc, 0, 0, hicon, size, size, 0, None, 0x0003)  # DI_NORMAL

    buf = ctypes.string_at(bits, size * size * 4)
    rows = []
    for y in range(size):
        row = bytearray()
        for x in range(size):
            i = (y * size + x) * 4
            b, g, r, a = buf[i], buf[i + 1], buf[i + 2], buf[i + 3]
            # DIB 是 BGRA，且我们已铺白底 → alpha 视为不透明
            row += bytes((r, g, b, 255))
        rows.append(bytes(row))

    gdi32.SelectObject(hdc, old)
    gdi32.DeleteObject(hbmp)
    gdi32.DeleteDC(hdc)
    user32.ReleaseDC(None, hdc_screen)
    return rows


def find_window(pid):
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def cb(hwnd, _lp):
        wpid = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(wpid))
        if wpid.value == pid and user32.IsWindowVisible(hwnd):
            if user32.GetWindowTextLengthW(hwnd) > 0:
                found.append(hwnd)
        return True

    user32.EnumWindows(cb, 0)
    return found[0] if found else None


def main():
    # 参数守卫（T-266 / D-48）：裸读 sys.argv[1] 会把 --flag 当成路径。
    # reject_unknown 返回的是**退出码**（0 = 通过），不是参数列表——
    # 位置参数要自己从 sys.argv 取。
    sys.path.insert(0, os.path.join(ROOT, "tools", "dev"))
    from _cliargs import reject_unknown
    rc = reject_unknown(sys.argv, script_name="dump_icons.py", max_positional=1)
    if rc != 0:
        return rc
    out_dir = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, ".tmp_shot")
    os.makedirs(out_dir, exist_ok=True)

    proc = subprocess.Popen([EXE])
    try:
        hwnd = None
        for _ in range(40):
            time.sleep(0.25)
            hwnd = find_window(proc.pid)
            if hwnd:
                break
        if not hwnd:
            print("❌ 没找到窗口")
            return 1

        targets = [("window-big", user32.SendMessageW(hwnd, WM_GETICON, ICON_BIG, 0)),
                   ("window-small", user32.SendMessageW(hwnd, WM_GETICON, ICON_SMALL, 0))]

        ok = True
        for name, hicon in targets:
            if not hicon:
                print(f"  ❌ {name}: 句柄为空")
                ok = False
                continue
            # 16 与 32 各导一张：16 看托盘/小图标，32 看大图标细节
            for size in (16, 32):
                rows = hicon_to_rgba(hicon, size)
                path = os.path.join(out_dir, f"icon-{name}-{size}.png")
                write_png(path, size, size, rows)
                print(f"  ✅ {name} @{size}px → {path}")

        print()
        print("请打开这些 PNG 肉眼确认是不是品牌图（猫头/渐变）。"
              "断言只能证明图标存在，证明不了图案对不对。")
        return 0 if ok else 1
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()


if __name__ == "__main__":
    sys.exit(main())