#!/usr/bin/env python3
"""T-250 样板视觉核对：启动程序 → 打开对话页 → 截图 → 关闭。

为什么需要它：自测通过只证明"逻辑对、控件存在"，不证明"看起来对"。
用户本轮的唯一诉求是视觉（描边/圆角/按钮不丑），必须用真图核对。

截图方式：PrintWindow（不用屏幕抓取，避免被其他窗口遮挡）。
注意 DWM 阴影会成为边缘伪影，判断时忽略窗口外 8px。
"""
import os
import shutil
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "test"))
from e2e_test import ipc  # noqa: E402

EXE = os.path.join(ROOT, "build-ninja", "bin", "DeskMate.exe")
OUT_DIR = os.path.join(ROOT, "docs", "design", "screenshots")


def stop_app():
    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    for _ in range(40):
        try:
            r = ipc("status", timeout=0.5)
            if not r:
                return
        except Exception:
            return
        time.sleep(0.1)


def grab(win_title_part, out_path):
    """用 PrintWindow 抓指定窗口。返回 (宽, 高) 或 None。"""
    import ctypes
    from ctypes import wintypes

    user32 = ctypes.WinDLL("user32", use_last_error=True)
    gdi32 = ctypes.WinDLL("gdi32", use_last_error=True)

    hwnd_target = [0]

    @ctypes.WINFUNCTYPE(ctypes.c_bool, wintypes.HWND, wintypes.LPARAM)
    def enum_proc(hwnd, _):
        buf = ctypes.create_unicode_buffer(256)
        user32.GetWindowTextW(hwnd, buf, 256)
        if buf.value == win_title_part and user32.IsWindowVisible(hwnd):
            hwnd_target[0] = hwnd
            return False
        return True

    user32.EnumWindows(enum_proc, 0)
    hwnd = hwnd_target[0]
    if not hwnd:
        return None

    rect = wintypes.RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(rect))
    w = rect.right - rect.left
    h = rect.bottom - rect.top
    if w <= 0 or h <= 0:
        return None

    hdc_win = user32.GetWindowDC(hwnd)
    hdc_mem = gdi32.CreateCompatibleDC(hdc_win)
    hbmp = gdi32.CreateCompatibleBitmap(hdc_win, w, h)
    gdi32.SelectObject(hdc_mem, hbmp)

    PW_RENDERFULLCONTENT = 0x00000002
    user32.PrintWindow(hwnd, hdc_mem, PW_RENDERFULLCONTENT)

    class BITMAPINFOHEADER(ctypes.Structure):
        _fields_ = [("biSize", wintypes.DWORD), ("biWidth", ctypes.c_long),
                    ("biHeight", ctypes.c_long), ("biPlanes", wintypes.WORD),
                    ("biBitCount", wintypes.WORD), ("biCompression", wintypes.DWORD),
                    ("biSizeImage", wintypes.DWORD), ("biXPelsPerMeter", ctypes.c_long),
                    ("biYPelsPerMeter", ctypes.c_long), ("biClrUsed", wintypes.DWORD),
                    ("biClrImportant", wintypes.DWORD)]

    bi = BITMAPINFOHEADER()
    bi.biSize = ctypes.sizeof(BITMAPINFOHEADER)
    bi.biWidth = w
    bi.biHeight = -h
    bi.biPlanes = 1
    bi.biBitCount = 32
    bi.biCompression = 0

    buf_size = w * h * 4
    buf = ctypes.create_string_buffer(buf_size)
    gdi32.GetDIBits(hdc_mem, hbmp, 0, h, buf, ctypes.byref(bi), 0)

    # 转 PNG（纯手写 BMP，避免依赖 PIL）
    import struct
    import zlib

    raw = bytearray()
    stride = w * 4
    for y in range(h):
        row = buf.raw[y * stride:(y + 1) * stride]
        raw.append(0)
        for x in range(w):
            b, g, r, a = row[x * 4:x * 4 + 4]
            raw.extend((r, g, b) if a else (r, g, b))

    def chunk(tag, data):
        return (struct.pack(">I", len(data)) + tag + data
                + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF))

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(raw), 6))
    png += chunk(b"IEND", b"")

    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    with open(out_path, "wb") as f:
        f.write(png)

    gdi32.DeleteObject(hbmp)
    gdi32.DeleteDC(hdc_mem)
    user32.ReleaseDC(hwnd, hdc_win)
    return (w, h)


def main():
    stop_app()
    print("启动程序…")
    subprocess.Popen([EXE], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    for _ in range(60):
        try:
            r = ipc("status", timeout=1.0)
            if r and r.get("ok"):
                print("程序已就绪")
                break
        except Exception:
            pass
        time.sleep(0.25)
    else:
        print("❌ 程序未能就绪")
        return 1

    time.sleep(1.0)
    print("打开对话页…")
    ipc("open-chat", timeout=2.0)
    time.sleep(1.6)

    out = os.path.join(OUT_DIR, "T-250-chat-with-messages.png")
    size = grab("和DeskMate聊聊", out)
    if size:
        print("✅ 当前状态截图 %s (%dx%d)" % (out, size[0], size[1]))
    else:
        print("❌ 未找到对话窗口")

    # 【空状态】必须另跑一趟：空状态只在历史为空时出现，而有消息的图又需要历史非空。
    # 做法：备份历史文件 → 截空状态 → 还原。用文件备份而不是 conv-truncate，
    # 因为 truncate 会 save() 落盘，万一中途失败就把用户对话弄丢了。
    hist = os.path.join(os.path.expanduser("~"), ".workbuddy", "pet-conversation.json")
    bak = hist + ".capture-bak"
    has_hist = os.path.isfile(hist)
    if has_hist:
        shutil.copy2(hist, bak)
        stop_app()
        with open(hist, "w", encoding="utf-8") as f:
            f.write('{"baseUrl":"","model":"","customEnabled":false,"messages":[]}')
        subprocess.Popen([EXE], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(60):
            try:
                r = ipc("status", timeout=1.0)
                if r and r.get("ok"):
                    break
            except Exception:
                pass
            time.sleep(0.25)
        time.sleep(0.8)
        ipc("open-chat", timeout=2.0)
        time.sleep(1.6)
        out_empty = os.path.join(OUT_DIR, "T-250-chat-empty.png")
        if grab("和DeskMate聊聊", out_empty):
            print("✅ 空状态截图 %s" % out_empty)
        # 还原用户历史
        stop_app()
        shutil.move(bak, hist)
        print("用户对话历史已还原")
        subprocess.Popen([EXE], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(60):
            try:
                r = ipc("status", timeout=1.0)
                if r and r.get("ok"):
                    break
            except Exception:
                pass
            time.sleep(0.25)
        time.sleep(0.8)
        ipc("open-chat", timeout=2.0)
        time.sleep(1.2)

    # 再抓一张带消息的状态：注入两条消息后重截
    try:
        ipc("conv-inject user | T-250 样板测试消息，用于核对气泡描边与圆角", timeout=2.0)
        ipc("conv-inject assistant | 这是DeskMate的回复。气泡现在用同色系描边，"
            "自己的消息是橙色底配深橙边，对方的是白底配浅米边。", timeout=2.0)
        time.sleep(1.2)
        out2 = os.path.join(OUT_DIR, "T-250-chat-with-messages.png")
        size2 = grab("和DeskMate聊聊", out2)
        if size2:
            print("✅ 带消息截图 %s" % out2)
    except Exception as e:
        print("（注入消息失败，可忽略：%s）" % e)

    # 设置页（T-250 起也改成软贴纸外壳，需要单独核对）
    try:
        ipc("open-settings", timeout=2.0)
        time.sleep(1.4)
        out3 = os.path.join(OUT_DIR, "T-250-settings-panel.png")
        if grab("DeskMate设置", out3):
            print("✅ 设置页截图 %s" % out3)
    except Exception as e:
        print("（设置页截图失败：%s）" % e)

    stop_app()
    print("程序已关闭")
    return 0


if __name__ == "__main__":
    sys.exit(main())