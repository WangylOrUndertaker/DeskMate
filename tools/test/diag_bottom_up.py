#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-970 诊断 2：批量滚动后「向上滚不动」是产品问题还是测试台时序问题？

现象（verify_chat_scroll_after_send.py 段 ①）：
  顶→底 0.998（正常）  底→上 0.000（纹丝不动）
而 diag_scroll_after_busy.py 里「从底部向上滚 3 格」是 0.993（正常）。

两者唯一差别：前者先做了 ±100 格的**大批量**滚动，后者只有 3 格。
假设 H1：大批量 PostMessage 灌入后，Qt 侧还在消化/惯性未停，
         紧接着的小批量滚动被吞掉。若 H1 成立，中间插一段沉降时间就好了。
假设 H2：真的存在"从底部第一次向上滚无效"的产品缺陷。

区分方法：同一次运行里做两组对照——
  A 组：-100 到底 → 立刻 +10（复现 verify 的时序）
  B 组：-100 到底 → 等 2s   → +10（多给沉降时间）
若 A 失败而 B 成功 ⇒ H1（测试台时序），产品无罪。
若两组都失败 ⇒ H2（产品缺陷），必须继续查。

用法：python tools/test/diag_bottom_up.py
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

from capture_shell import find_windows, capture   # noqa: E402
from e2e_test import ipc                          # noqa: E402

# ── 默认屏蔽（用户要求，D-87 ⑥）──────────────────────────────────
# 用户原话：「测试页面滚动会直接攻击我的鼠标」。
# 本脚本会注入滚轮/点击消息，运行期间真实指针被占用，人无法正常用电脑。
# 需要复验时把 DISABLED 改成 False——**不要删掉这一行**：
# 删掉等于让下一个人随手一跑就又抢一次鼠标。
DISABLED = True


def send(cmd, arg=""):
    line = f"{cmd} {arg}".strip() if arg else cmd
    try:
        return ipc(line, timeout=30.0) or {}
    except Exception as exc:                      # noqa: BLE001
        print(f"  [ipc 异常] {line[:50]} → {exc}")
        return {}


user32 = ctypes.WinDLL("user32", use_last_error=True)
WM_MOUSEWHEEL = 0x020A
WM_MOUSEMOVE = 0x0200


class RECT(ctypes.Structure):
    _fields_ = [("left", wintypes.LONG), ("top", wintypes.LONG),
                ("right", wintypes.LONG), ("bottom", wintypes.LONG)]


class POINT(ctypes.Structure):
    _fields_ = [("x", wintypes.LONG), ("y", wintypes.LONG)]


def client_offset(hwnd):
    r = RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(r))
    pt = POINT(0, 0)
    user32.ClientToScreen(hwnd, ctypes.byref(pt))
    return pt.x - r.left, pt.y - r.top


def lp(x, y):
    return ((y & 0xFFFF) << 16) | (x & 0xFFFF)


def wheel(hwnd, x, y, notches, gap=0.10):
    user32.PostMessageW(hwnd, WM_MOUSEMOVE, 0, lp(x, y))
    time.sleep(0.12)
    pt = POINT(x, y)
    user32.ClientToScreen(hwnd, ctypes.byref(pt))
    for _ in range(abs(notches)):
        delta = 120 if notches > 0 else -120
        user32.PostMessageW(hwnd, WM_MOUSEWHEEL,
                            (delta & 0xFFFF) << 16, lp(pt.x, pt.y))
        time.sleep(gap)


def diff(a, b):
    da, db = open(a, "rb").read(), open(b, "rb").read()
    if da == db:
        return 0.0
    n = min(len(da), len(db))
    idx = list(range(0, n, max(1, n // 4000)))
    return sum(1 for i in idx if da[i] != db[i]) / max(1, len(idx))


def main():
    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
    time.sleep(0.6)
    os.makedirs(OUT, exist_ok=True)

    proc = subprocess.Popen([EXE])
    time.sleep(3.6)
    wins = find_windows(proc.pid)
    if not wins:
        print("❌ 找不到主窗")
        return 1
    hwnd, _, w, h = wins[0]
    dx, dy = client_offset(hwnd)
    print(f"主窗 {w}x{h} 偏移 {dx},{dy}")

    for i in range(1, 13):
        role = "user" if i % 2 == 1 else "assistant"
        send("conv-inject", f"{role} | 第 {i} 条：诊断底部向上滚。")
    time.sleep(1.5)

    cx, cy = int(w * 0.62) - dx, int(h * 0.45) - dy

    # ── A 组：大批量到底后立刻向上滚（复现 verify 段① 的时序）────────
    wheel(hwnd, cx, cy, -100)
    a_bottom = os.path.join(OUT, "d2-A-bottom.png")
    capture(hwnd, a_bottom)
    wheel(hwnd, cx, cy, 10)
    a_up = os.path.join(OUT, "d2-A-up.png")
    capture(hwnd, a_up)
    dA = diff(a_bottom, a_up)
    print(f"A 组（-100 到底 → 立刻 +10）：{dA:.3f}")

    # ── B 组：大批量到底后等 2s 再向上滚 ──────────────────────────
    wheel(hwnd, cx, cy, -100)
    time.sleep(2.0)
    b_bottom = os.path.join(OUT, "d2-B-bottom.png")
    capture(hwnd, b_bottom)
    wheel(hwnd, cx, cy, 10)
    b_up = os.path.join(OUT, "d2-B-up.png")
    capture(hwnd, b_up)
    dB = diff(b_bottom, b_up)
    print(f"B 组（-100 到底 → 等 2s → +10）：{dB:.3f}")

    # ── C 组：一次性少量到底（-12）后立刻向上滚 ────────────────────
    # 若 C 成功，说明与"批量大小"有关，不是"在底部就不能向上滚"。
    wheel(hwnd, cx, cy, -12)
    c_bottom = os.path.join(OUT, "d2-C-bottom.png")
    capture(hwnd, c_bottom)
    wheel(hwnd, cx, cy, 3)
    c_up = os.path.join(OUT, "d2-C-up.png")
    capture(hwnd, c_up)
    dC = diff(c_bottom, c_up)
    print(f"C 组（-12 到底 → 立刻 +3）：{dC:.3f}")

    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)

    print()
    if dA < 0.005 and dB >= 0.005:
        print("结论：H1 成立 —— 大批量灌入后需要沉降时间，产品无缺陷，测试台时序问题")
    elif dB < 0.005:
        print("结论：H2 成立 —— 到达底部后向上滚真的无效，是产品缺陷，需继续定位")
    else:
        print("结论：两组都正常，verify 段① 的 0.000 是更偶然的时序问题")
    return 0


if __name__ == "__main__":
    if DISABLED:
        print("⏸  本脚本已屏蔽，未执行任何操作（不启动程序、不动鼠标）。")
        print("   原因：本脚本靠大批量注入滚轮消息定位问题，会干扰真实鼠标。")
        print("         用户要求「测试页面滚动会直接攻击我的鼠标」，故默认关闭。")
        print("   需启用：把 diag_bottom_up.py 里的 DISABLED 改为 False。")
        sys.exit(0)
    sys.exit(main())