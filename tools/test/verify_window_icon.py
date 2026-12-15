#!/usr/bin/env python3
"""核对窗口图标与任务栏可见性（T-917）。

为什么必须单独验证：`--selftest` 的 E4 只查「exe 内嵌图标能否 LoadImage」，
它证明资源在，**不证明窗口用了它**。这两件事完全不同——

  · 资源在：LoadImageW("IDI_APPICON") 成功
  · 窗口用了：WM_GETICON 返回非 0

不设 QWindow::setIcon 时前者全绿、后者为 0，任务栏显示通用默认图标。
同理"任务栏有没有这个程序"只能看 WS_EX_TOOLWINDOW / 是否被设为不显示。

用法：python tools/test/verify_window_icon.py
退出码 0 = 两项都正常。
"""
import ctypes
import os
import subprocess
import sys
import time
from ctypes import wintypes

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
EXE = os.path.join(ROOT, "build-ninja", "bin", "DeskMate.exe")

user32 = ctypes.WinDLL("user32", use_last_error=True)

WM_GETICON = 0x007F
ICON_SMALL = 0
ICON_BIG = 1
ICON_SMALL2 = 2
GWL_EXSTYLE = -20
WS_EX_TOOLWINDOW = 0x00000080


def find_window(pid):
    """返回该进程第一个可见且带标题的顶层窗口。"""
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def cb(hwnd, _lp):
        wpid = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(wpid))
        if wpid.value == pid and user32.IsWindowVisible(hwnd):
            n = user32.GetWindowTextLengthW(hwnd)
            if n > 0:
                found.append(hwnd)
        return True

    user32.EnumWindows(cb, 0)
    return found[0] if found else None


def main():
    proc = subprocess.Popen([EXE])
    try:
        hwnd = None
        for _ in range(40):
            time.sleep(0.25)
            hwnd = find_window(proc.pid)
            if hwnd:
                break
        if not hwnd:
            print("❌ 没找到窗口，无法验证")
            return 1

        ok = True

        # ---- 1. 窗口图标（标题栏左上角 + 任务栏按钮都用它）----
        for name, kind in (("ICON_BIG", ICON_BIG), ("ICON_SMALL", ICON_SMALL),
                           ("ICON_SMALL2", ICON_SMALL2)):
            h = user32.SendMessageW(hwnd, WM_GETICON, kind, 0)
            mark = "✅" if h else "❌"
            print(f"  {mark} WM_GETICON({name}) = {h}")
            if not h:
                ok = False

        # ---- 2. 任务栏可见性 ----
        # WS_EX_TOOLWINDOW 的窗口**不进任务栏**。Qt 的 Qt::Tool 就设这个位，
        # 所以 AppShell::attachWindow 里那句 setFlag(Qt::Tool, false) 是
        # "能在任务栏看到"的前提，不是随手写的。
        ex = user32.GetWindowLongW(hwnd, GWL_EXSTYLE)
        is_tool = bool(ex & WS_EX_TOOLWINDOW)
        print(f"  {'❌' if is_tool else '✅'} WS_EX_TOOLWINDOW = {is_tool}"
              f"（True 表示不进任务栏）")
        if is_tool:
            ok = False

        print()
        print("✅ 窗口图标与任务栏可见性均正常" if ok else "❌ 存在问题，见上")
        return 0 if ok else 1
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()


if __name__ == "__main__":
    sys.exit(main())