#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-969：全部页面的滚动能力实测（真实窗口 + 真实鼠标消息）。

⚠⚠ 本脚本默认**已屏蔽**，不会执行任何操作（见文件末尾 DISABLED 开关）。
   原因：用户 2026-12-16 明确要求——
   「这个页面滚动的功能测试通过后，后续不需要测试滚动了，先把目前这个测试代码
     屏蔽掉，后续按需要开启，测试页面滚动会直接攻击我的鼠标」。
   运行它会抢占/移动物理鼠标指针，正在用电脑的人会被打断。

   要重新启用：把下面 DISABLED 改成 False。
   本脚本**已经验证过并通过**（2026-12-16，四个页面连跑三次全部 ✅），
   结论记录在 docs/dev/tasks/T-969.md，不必重复执行。

原用途说明（保留供以后查阅）：
用户原话：「我们所有页面需要支持滚动啊」。
逐个页面（对话/待办/功能/设置）发滚轮消息，用**图像差分**判断
页面是否真的动了——不看内部状态，因为 QML 的 contentY 读不到，而且
"有没有可滚动区域"和"滚轮能不能滚它"是两件事，只有像素能同时证明。

用法（需先 DISABLED=False）：python tools/test/verify_all_pages_scroll.py
退出码 0 = 全部页面都能滚动。
"""
import ctypes
import os
import subprocess
import sys
import time
from ctypes import wintypes

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "test"))
EXE = os.path.join(ROOT, "build-ninja", "bin", "DeskMate.exe")
OUT = os.path.join(ROOT, "build-ninja", "shots")

# 总开关。True = 屏蔽（默认），不启动程序、不发任何输入消息。
# 为什么默认屏蔽：见文件头说明——用户要求测试通过后先停用，避免抢占鼠标。
DISABLED = True

from capture_shell import find_windows, capture   # noqa: E402
from e2e_test import ipc                          # noqa: E402


def send(cmd):
    try:
        return ipc(cmd, timeout=8.0) or {}
    except Exception as exc:                      # noqa: BLE001
        print(f"  [ipc 异常] {cmd[:50]} → {exc}")
        return {}

user32 = ctypes.WinDLL("user32", use_last_error=True)
WM_MOUSEWHEEL = 0x020A
WM_MOUSEMOVE = 0x0200
WM_LBUTTONDOWN = 0x0201
WM_LBUTTONUP = 0x0202
MOUSEEVENTF_WHEEL = 0x0800


class MOUSEINPUT(ctypes.Structure):
    _fields_ = [("dx", wintypes.LONG), ("dy", wintypes.LONG),
                ("mouseData", wintypes.DWORD), ("dwFlags", wintypes.DWORD),
                ("time", wintypes.DWORD),
                ("dwExtraInfo", ctypes.POINTER(ctypes.c_ulong))]


class INPUT(ctypes.Structure):
    _fields_ = [("type", wintypes.DWORD), ("mi", MOUSEINPUT)]


class RECT(ctypes.Structure):
    _fields_ = [("left", wintypes.LONG), ("top", wintypes.LONG),
                ("right", wintypes.LONG), ("bottom", wintypes.LONG)]


class POINT(ctypes.Structure):
    _fields_ = [("x", wintypes.LONG), ("y", wintypes.LONG)]


def client_offset(hwnd):
    """截图（整窗）坐标 → 客户区坐标 的偏移。理由见 verify_ctxmenu_scroll.py。"""
    r = RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(r))
    pt = POINT(0, 0)
    user32.ClientToScreen(hwnd, ctypes.byref(pt))
    return pt.x - r.left, pt.y - r.top


def lparam(x, y):
    return ((y & 0xFFFF) << 16) | (x & 0xFFFF)


def click(hwnd, x, y):
    """左键点击（PostMessage；SendInput 在本环境被拦，见 wheel() 注释）。"""
    lp = lparam(x, y)
    user32.PostMessageW(hwnd, WM_LBUTTONDOWN, 0x0001, lp)
    time.sleep(0.06)
    user32.PostMessageW(hwnd, WM_LBUTTONUP, 0, lp)
    time.sleep(0.85)


def wheel(hwnd, x, y, notches):
    """发滚轮消息（PostMessage，客户区坐标 + 先移入 hover）。

    ⚠ 这里踩过两个方向的坑，都写下来：
    ① `SendInput` 发真实输入事件**在本环境被安全策略拦掉**（四页全 0 差异，
       连本来就正常的对话页也一起失败）——沙箱不允许注入系统级输入。
       所以只能用 PostMessage 投递到目标窗口。
    ② PostMessage 的 WM_MOUSEWHEEL **lParam 必须是屏幕坐标**（Win32 文档），
       而 WM_MOUSEMOVE 的 lParam 是**客户区坐标**。两者不一致，容易搞混。
    ③ 投递滚轮前必须先 WM_MOUSEMOVE 让 Qt 更新 hover 目标，
       否则 QQuickWindow 不知道该把 wheel 派发给哪个 item。
    """
    # 先移入（客户区坐标）
    user32.PostMessageW(hwnd, WM_MOUSEMOVE, 0, lparam(x, y))
    time.sleep(0.12)
    pt = POINT(x, y)
    user32.ClientToScreen(hwnd, ctypes.byref(pt))
    for _ in range(abs(notches)):
        delta = 120 if notches > 0 else -120
        # WM_MOUSEWHEEL：lParam 用**屏幕**坐标
        user32.PostMessageW(hwnd, WM_MOUSEWHEEL,
                            (delta & 0xFFFF) << 16, lparam(pt.x, pt.y))
        time.sleep(0.10)
    time.sleep(0.5)


def img_diff(a, b):
    if not (os.path.isfile(a) and os.path.isfile(b)):
        return 1.0
    da, db = open(a, "rb").read(), open(b, "rb").read()
    if da == db:
        return 0.0
    n = min(len(da), len(db))
    if n == 0:
        return 1.0
    step = max(1, n // 4000)
    return sum(1 for i in range(0, n, step) if da[i] != db[i]) \
        / max(1, len(list(range(0, n, step))))


def main():
    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
    time.sleep(0.6)
    os.makedirs(OUT, exist_ok=True)

    proc = subprocess.Popen([EXE])
    time.sleep(3.6)
    pid = proc.pid

    wins = find_windows(pid)
    if not wins:
        print("❌ 找不到主窗")
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
        return 1
    hwnd, title, w, h = wins[0]
    dx, dy = client_offset(hwnd)
    print(f"主窗 {w}x{h}（客户区偏移 {dx},{dy}）")

    # ⚠ 待办页必须**先有内容**才谈得上滚动。
    # 第一次跑这个脚本时待办页是空的，图像差异 0.000，我差点把它判成
    # "待办页不可滚动"——那是**测试前提不成立**，不是产品 bug。
    # 空列表无论滚轮怎么发都不会变，判据永远为假。
    # 所以先注入 14 条（超过一屏），让"可滚动"这个前提成立。
    for i in range(1, 15):
        send(f"todo-add 滚动验证待办 {i:02d} | +{600000 + i * 60000}")

    # 导航项在左栏，纵向依次排布。用截图坐标算，再转客户区。
    # 从 MainWindow.qml：navPane 宽 ~190，首项 y≈110，每项高 ~52
    nav_items = [("对话", 110), ("待办", 162), ("功能", 214), ("设置", 266)]
    # 滚动目标点：内容区中央（避开左栏与底部输入框）
    cx_s, cy_s = int(w * 0.62), int(h * 0.45)
    cx, cy = cx_s - dx, cy_s - dy

    fails = []
    for name, navy in nav_items:
        click(hwnd, int(w * 0.09) - dx, navy - dy)
        time.sleep(0.5)

        before = os.path.join(OUT, f"t969-page-{name}-before.png")
        capture(hwnd, before)
        # ⚠ 先向下滚到底，再向上滚——否则上一轮遗留的滚动位置会让
        # "向上滚"一开始就贴在顶部，图像零变化，被误判成"不可滚动"。
        # 这是本脚本第一次跑出的假失败：待办页上一轮已滚到顶，
        # 第二次跑时向上滚自然无变化，但列表本来就能滚。
        wheel(hwnd, cx, cy, -20)             # 先到底（超过一屏的格数）
        wheel(hwnd, cx, cy, 5)               # 再向上滚
        after = os.path.join(OUT, f"t969-page-{name}-after.png")
        capture(hwnd, after)

        d = img_diff(before, after)
        ok = d >= 0.005
        print(f"  {name}页：滚动前后图像差异 {d:.3f}  "
              f"{'✅ 可滚动' if ok else '❌ 没有滚动'}")
        if not ok:
            fails.append(f"{name}页不可滚动")

    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)

    print()
    if fails:
        print(f"❌ 失败项：{'、'.join(fails)}")
        print("   截图在 build-ninja/shots/t969-page-*.png")
        return 1
    print("✅ 四个页面全部可滚动")
    return 0


if __name__ == "__main__":
    if DISABLED:
        print("⏸  本脚本已屏蔽，未执行任何操作（不启动程序、不动鼠标）。")
        print("   原因：滚动能力已验证通过，用户要求先屏蔽，避免测试抢占鼠标。")
        print("   需启用：把 verify_all_pages_scroll.py 里的 DISABLED 改为 False。")
        sys.exit(0)
    sys.exit(main())