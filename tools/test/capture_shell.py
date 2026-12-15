#!/usr/bin/env python3
"""T-286 外壳视觉核对：启动 --shell → PrintWindow 截图 → 关闭。

为什么必须截图：自测通过只证明「逻辑对、控件存在」，不证明「看起来对」。
本轮已经真实踩到一次——页面因为 QML import 错误**完全没渲染**，
而 11 项断言仍然全绿（它们只检查 C++ 状态与 objectName 是否可达，
不检查像素）。只有真图能发现那种问题。
"""
import ctypes
from ctypes import wintypes
import os
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "dev"))
sys.path.insert(0, os.path.join(ROOT, "tools", "test"))
EXE = os.path.join(ROOT, "build-ninja", "bin", "SpiritPet.exe")
OUT_DIR = os.path.join(ROOT, "docs", "design", "screenshots")

user32 = ctypes.WinDLL("user32", use_last_error=True)
gdi32 = ctypes.WinDLL("gdi32", use_last_error=True)

PW_RENDERFULLCONTENT = 0x00000002


class RECT(ctypes.Structure):
    _fields_ = [("left", wintypes.LONG), ("top", wintypes.LONG),
                ("right", wintypes.LONG), ("bottom", wintypes.LONG)]


def find_windows(pid):
    """列出该进程的全部顶层窗口（有标题的）。"""
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def cb(hwnd, _lparam):
        wpid = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(wpid))
        if wpid.value == pid and user32.IsWindowVisible(hwnd):
            n = user32.GetWindowTextLengthW(hwnd)
            buf = ctypes.create_unicode_buffer(n + 1)
            user32.GetWindowTextW(hwnd, buf, n + 1)
            r = RECT()
            user32.GetWindowRect(hwnd, ctypes.byref(r))
            found.append((hwnd, buf.value, r.right - r.left, r.bottom - r.top))
        return True

    user32.EnumWindows(cb, 0)
    return found


def capture(hwnd, path):
    """PrintWindow 抓图（不用屏幕抓取，避免被其他窗口遮挡）。"""
    r = RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(r))
    w, h = r.right - r.left, r.bottom - r.top
    if w <= 0 or h <= 0:
        return False

    hdc = user32.GetWindowDC(hwnd)
    mem = gdi32.CreateCompatibleDC(hdc)
    bmp = gdi32.CreateCompatibleBitmap(hdc, w, h)
    gdi32.SelectObject(mem, bmp)

    ok = user32.PrintWindow(hwnd, mem, PW_RENDERFULLCONTENT)

    class BITMAPINFOHEADER(ctypes.Structure):
        _fields_ = [("biSize", wintypes.DWORD), ("biWidth", wintypes.LONG),
                    ("biHeight", wintypes.LONG), ("biPlanes", wintypes.WORD),
                    ("biBitCount", wintypes.WORD), ("biCompression", wintypes.DWORD),
                    ("biSizeImage", wintypes.DWORD), ("biXPelsPerMeter", wintypes.LONG),
                    ("biYPelsPerMeter", wintypes.LONG), ("biClrUsed", wintypes.DWORD),
                    ("biClrImportant", wintypes.DWORD)]

    bi = BITMAPINFOHEADER()
    bi.biSize = ctypes.sizeof(BITMAPINFOHEADER)
    bi.biWidth = w
    bi.biHeight = -h
    bi.biPlanes = 1
    bi.biBitCount = 32
    bi.biCompression = 0

    buf = ctypes.create_string_buffer(w * h * 4)
    gdi32.GetDIBits(mem, bmp, 0, h, buf, ctypes.byref(bi), 0)

    gdi32.DeleteObject(bmp)
    gdi32.DeleteDC(mem)
    user32.ReleaseDC(hwnd, hdc)

    # 写 PNG（不依赖 PIL：手写 BMP→PNG 太麻烦，改用 Qt 的 qpm？也未必有。
    # 这里退一步写 BGRA 原始数据 + 用 Python 自带 zlib 组 PNG）
    write_png(path, buf.raw, w, h)
    return ok


def write_png(path, bgra, w, h):
    """把 BGRA 缓冲写成 PNG（纯标准库，不引入 Pillow）。"""
    import struct
    import zlib

    rows = []
    for y in range(h):
        row = bytearray(b"\x00")   # filter type 0
        for x in range(w):
            i = (y * w + x) * 4
            b, g, r, a = bgra[i], bgra[i + 1], bgra[i + 2], bgra[i + 3]
            row += bytes((r, g, b))
        rows.append(bytes(row))
    raw = b"".join(rows)

    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 6))
    png += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


ARGS_HELP = """用法：python tools/test/capture_shell.py [页面]

页面：chat（默认）| todo | features | settings
截图输出到 docs/design/screenshots/T-286-shell[-<页面>].png
"""

PAGES = {"chat", "todo", "features", "settings"}


def parse_args(argv):
    """参数守卫（T-266 / D-48）：用项目共享模块，而不是自己裸读 sys.argv。

    为什么必须守：这个脚本可能被 `--check` 之类的参数误调用，
    裸读 sys.argv[1] 会把 "--check" 当成页面名传给程序，
    表现为"截了一张空图"而不是"报错"——报错信息误导排查方向。
    """
    from _cliargs import reject_unknown
    reject_unknown(argv, allow_flags=("-h", "--help"),
                   script_name="capture_shell.py", max_positional=1)
    rest = [a for a in argv[1:] if not a.startswith("-")]
    if not rest:
        return ""
    page = rest[0]
    if page not in PAGES:
        raise SystemExit(f"未知页面：{page}（可选：{', '.join(sorted(PAGES))}）\n{ARGS_HELP}")
    return page


def main():
    page = parse_args(sys.argv)
    if "-h" in sys.argv or "--help" in sys.argv:
        print(ARGS_HELP)
        return 0
    os.makedirs(OUT_DIR, exist_ok=True)
    subprocess.run(["taskkill", "/IM", "SpiritPet.exe", "/F"],
                   capture_output=True)
    time.sleep(0.5)

    args = [EXE, "--shell"]
    # 页面在 parse_args 里已校验过，直接拼参数
    if page:
        args += ["--page", page]
    proc = subprocess.Popen(args, cwd=ROOT)
    time.sleep(2.5)

    wins = find_windows(proc.pid)
    print(f"进程 {proc.pid} 的可见窗口：")
    for hwnd, title, w, h in wins:
        print(f"  hwnd={hwnd} title={title!r} {w}x{h}")

    target = None
    for hwnd, title, w, h in wins:
        if w > 400 and h > 300:      # 主窗（排除托盘隐藏窗）
            target = (hwnd, title, w, h)
            break

    if not target:
        print("❌ 没找到主窗口")
        proc.terminate()
        return 1

    hwnd, title, w, h = target
    name = f"T-286-shell{('-' + page) if page else ''}.png"
    path = os.path.join(OUT_DIR, name)
    ok = capture(hwnd, path)
    print(f"{'✅' if ok else '⚠'} 截图: {path}  ({w}x{h})")

    proc.terminate()
    try:
        proc.wait(timeout=5)
    except subprocess.TimeoutExpired:
        proc.kill()
    return 0


if __name__ == "__main__":
    sys.exit(main())