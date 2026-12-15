#!/usr/bin/env python3
"""T-277 功能手册页视觉核对：启动 → 打开手册 → 逐分类截图 → 关闭。

为什么需要：E25 断言的是"分类数/条目数/飞书同源/配置迁出/窗口能开"，
这些**都不覆盖**"看起来对不对"。本轮新增了页签行、条目表格、内嵌配置卡片，
典型缺陷（页签挤行、示例话术溢出卡片、配置区把表格推变形、切分类后停在越界滚动位置）
只有真图能发现。

复用 capture_ui.py 的 grab()（PrintWindow，不用屏幕抓取，避免被其他窗口遮挡）。

切分类走的是真实命令通道 `open-features <category>`：
C++ 侧 setProperty("currentCategory", ...) → QML 属性绑定，与页签 onClicked
写的是**同一个属性**。所以截图能证明"这个分类渲染成什么样"。
它**不能**证明"页签可点"——那由 E25 断言页签控件存在且宽度非零来覆盖。
这条边界写在这里，免得下一个人拿截图当点击证据。

用法：python tools/test/capture_manual.py
产物：docs/design/screenshots/T-277-manual-<分类>.png
"""
import os
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "test"))
from e2e_test import ipc            # noqa: E402
from capture_ui import stop_app, EXE, OUT_DIR   # noqa: E402


def grab_by_hwnd(hwnd, out_path):
    """PrintWindow 抓指定 hwnd 存 PNG。返回 (w, h) 或 None。

    为什么不用 capture_ui.grab()：它内部用 EnumWindows 按标题找窗口，
    在本环境的独立脚本进程里枚举不到（见 _find_window 的说明）。
    这里接收已找到的 hwnd，绕开那一步，其余实现与它一致
    （PrintWindow + 手写 PNG，避免依赖 PIL）。
    """
    import ctypes
    import struct
    import zlib
    from ctypes import wintypes

    user32 = ctypes.WinDLL("user32", use_last_error=True)
    gdi32 = ctypes.WinDLL("gdi32", use_last_error=True)

    rect = wintypes.RECT()
    if not user32.GetWindowRect(hwnd, ctypes.byref(rect)):
        return None
    w = rect.right - rect.left
    h = rect.bottom - rect.top
    if w <= 0 or h <= 0:
        return None

    hdc_win = user32.GetWindowDC(hwnd)
    hdc_mem = gdi32.CreateCompatibleDC(hdc_win)
    hbmp = gdi32.CreateCompatibleBitmap(hdc_win, w, h)
    gdi32.SelectObject(hdc_mem, hbmp)

    PW_RENDERFULLCONTENT = 0x00000002
    if not user32.PrintWindow(hwnd, hdc_mem, PW_RENDERFULLCONTENT):
        gdi32.DeleteObject(hbmp)
        gdi32.DeleteDC(hdc_mem)
        user32.ReleaseDC(hwnd, hdc_win)
        return None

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
    bi.biHeight = -h          # 负值 = 自上而下
    bi.biPlanes = 1
    bi.biBitCount = 32
    bi.biCompression = 0

    buf = ctypes.create_string_buffer(w * h * 4)
    gdi32.GetDIBits(hdc_mem, hbmp, 0, h, buf, ctypes.byref(bi), 0)

    raw = bytearray()
    stride = w * 4
    for y in range(h):
        row = buf.raw[y * stride:(y + 1) * stride]
        raw.append(0)
        for x in range(w):
            b, g, r, a = row[x * 4:x * 4 + 4]
            raw.extend((r, g, b))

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

TITLE = "DeskMate能做什么"

# 抓窗口时同时试标题与 Qt 窗口类名。
# 为什么不能只靠标题：无边框窗口（FramelessWindowHint）下，Qt 可能不把 title
# 写到 Win32 的 caption 上，GetWindowTextW 拿回空串——于是"窗口明明开着，
# 脚本却说抓不到"。这类现象极易被误判成"功能坏了"。
# 类名形如 "Qt652QWindowIcon"，用前缀匹配更稳（数字随 Qt 版本变）。
WIN_TITLE_HINTS = (TITLE,)
WIN_CLASS_PREFIX = "Qt"
CATEGORIES = ["reminder", "web", "feishu", "ai"]


def safe_ipc(cmd, timeout=1.0):
    """ipc() 在管道未就绪时会抛异常（不是返回空 dict）。

    直接调用会在"程序还在启动"这个正常阶段崩掉脚本，
    而脚本崩掉看起来像"功能坏了"——这是最容易误判的一类假失败。
    """
    try:
        return ipc(cmd, timeout=timeout)
    except Exception:
        return {}


def _find_window():
    """按标题找窗口，返回 hwnd 或 0。

    用 FindWindowW 而不是 EnumWindows 遍历：
    本环境实测 EnumWindows 在**独立脚本进程**里枚举不到目标窗口
    （同一段逻辑在当前进程里跑却找得到），而 FindWindowW 每次都稳。
    功能上两者等价，但少一个会误报"窗口没出现"的失败点。
    """
    import ctypes
    from ctypes import wintypes

    user32 = ctypes.WinDLL("user32", use_last_error=True)
    hwnd = user32.FindWindowW(None, TITLE)
    if hwnd and user32.IsWindowVisible(hwnd):
        return hwnd
    return 0


def _wait_window(timeout):
    """等到标题匹配的可见窗口出现。返回 hwnd 或 0。

    单独抽出来是为了把"窗口有没有出来"与"图抓得对不对"分开报错。
    混在一起时，一个抓图失败会看起来像"功能坏了"。
    """
    deadline = time.time() + timeout
    while time.time() < deadline:
        h = _find_window()
        if h:
            return h
        time.sleep(0.25)
    return 0


def main():
    stop_app()
    # 必须等旧实例彻底退出再启动新的。
    #
    # 这里踩过一次真坑：stop_app() 只等"管道不再回话"，而进程真正退出、
    # 单实例锁释放还需要一点时间。在这段窗口期里 Popen 起的新进程会被
    # 单实例保护**静默挡掉**，于是：
    #   · ipc("open-features") 回 ok  → 它连的是**旧进程**（还没死透）的管道
    #   · FindWindowW 找不到手册窗口 → 因为新进程根本没跑到那一步
    # 表现就是"命令说成功了，但窗口不存在"——很容易误判成功能坏了。
    time.sleep(1.5)
    proc = subprocess.Popen([EXE], cwd=ROOT,
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        for _ in range(60):
            if safe_ipc("status", timeout=0.5):
                break
            time.sleep(0.2)
        else:
            print("❌ 程序没起来")
            return 1

        # status 能回话之后，还要再等一会儿才发 open-features。
        #
        # 为什么要等：管道在窗口系统就绪**之前**就能应答。此刻发 open-features，
        # 信号会发出去，但 QML 组件创建依赖事件循环已经跑起来；
        # 太早发时窗口创建被排到后面，而脚本这边立刻去找窗口 → 找不到。
        # 表现同样是"命令回 ok 但窗口不存在"，与单实例那个坑症状一致、原因不同。
        time.sleep(1.5)

        # 默认分类先拍一张（不带参数 = 用户点菜单看到的那一页）
        r = safe_ipc("open-features", timeout=3.0)
        if not r or not r.get("ok"):
            print(f"❌ open-features 失败：{r}")
            return 1
        print(f"分类：{r.get('categories')}")
        print(f"总条目：{r.get('totalEntries')}")

        # 等窗口出现并完成首次渲染。
        #
        # 这里分两步，而不是直接轮询抓图：
        #   ① 先用 _wait_window 确认窗口**真的映射出来了**；
        #   ② 再抓图。
        # 原因：抓图函数失败时只返回 None，分不清"窗口还没出来"和"抓图环节失败"。
        # 先做①，出问题时报错位置才精确。
        hwnd = _wait_window(15.0)
        if not hwnd:
            print("❌ 手册窗口没出现（FindWindowW 按标题找不到）")
            return 1
        time.sleep(0.8)      # 让首帧渲染完成

        first = os.path.join(OUT_DIR, "T-277-manual-default.png")
        size = grab_by_hwnd(hwnd, first)
        if not size:
            print("❌ 窗口在、但抓图失败（PrintWindow 返回 0）")
            return 1
        print(f"✅ 默认分类 {size[0]}x{size[1]} → {first}")

        failed = []
        for cat in CATEGORIES:
            # 走真实命令通道切分类（第二次调用时窗口已存在，只更新属性）
            rr = safe_ipc(f"open-features {cat}", timeout=3.0)
            if not rr or not rr.get("ok"):
                failed.append(cat)
                print(f"❌ 切 {cat} 失败：{rr}")
                continue
            time.sleep(0.7)     # 等绑定刷新 + 重排版
            out = os.path.join(OUT_DIR, f"T-277-manual-{cat}.png")
            sz = grab_by_hwnd(_find_window(), out)
            if sz:
                print(f"✅ {cat} {sz[0]}x{sz[1]} → {out}")
            else:
                failed.append(cat)
                print(f"❌ {cat} 抓不到窗口")

        return 1 if failed else 0
    finally:
        try:
            safe_ipc("quit", timeout=2.0)
        except Exception:
            pass
        time.sleep(0.5)
        if proc.poll() is None:
            proc.terminate()


if __name__ == "__main__":
    sys.exit(main())