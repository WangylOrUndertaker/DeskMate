#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-970 诊断：区分「滚了又被弹回」与「滚轮事件根本没送达」。

背景：verify_chat_scroll_after_send.py 的 ③ 段（busy 结束后）稳定失败，
before/after 两张截图**字节完全相同**。有两种可能，必须实测区分：
  A. 滚轮生效了，但随即被 positionViewAtEnd() 拽回原位
     → 立刻截图（不等 settle）应看到位置变化
  B. 滚轮事件压根没到 ListView
     → 立刻截图也是零变化

判据：wheel 后 **0.05s 内**抓一张，与滚前比。
  有差异 = A（自动贴底在抢）；无差异 = B（事件没送达）。

用法：python tools/test/diag_scroll_after_busy.py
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


def wheel_raw(hwnd, x, y, notches, settle=0.0):
    """发滚轮，settle 控制发完等多久（默认不等）。"""
    user32.PostMessageW(hwnd, WM_MOUSEMOVE, 0, lp(x, y))
    time.sleep(0.12)
    pt = POINT(x, y)
    user32.ClientToScreen(hwnd, ctypes.byref(pt))
    for _ in range(abs(notches)):
        delta = 120 if notches > 0 else -120
        user32.PostMessageW(hwnd, WM_MOUSEWHEEL,
                            (delta & 0xFFFF) << 16, lp(pt.x, pt.y))
        time.sleep(0.10)
    if settle:
        time.sleep(settle)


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
    print(f"主窗 {w}x{h} 客户区偏移 {dx},{dy}")

    for i in range(1, 13):
        role = "user" if i % 2 == 1 else "assistant"
        send("conv-inject", f"{role} | 第 {i} 条：诊断滚轮事件是否送达。")
    time.sleep(1.2)

    cx, cy = int(w * 0.62) - dx, int(h * 0.45) - dy

    # 走一遍真实发送，让状态进入"busy 结束后"
    send("conv-send", "诊断：请回复一句简短的话")
    deadline = time.time() + 60
    while time.time() < deadline:
        if not send("conv-status").get("busy"):
            break
        time.sleep(0.5)
    print("busy 已结束，等待 2s 让布局稳定")
    time.sleep(2.0)

    # ── 关键实验：滚轮后立刻抓图（不等 settle）──────────────────────
    base = os.path.join(OUT, "diag-0-base.png")
    capture(hwnd, base)

    # 先向下滚到底（对齐到确定的底部状态）
    wheel_raw(hwnd, cx, cy, -20, settle=0.4)
    bottom = os.path.join(OUT, "diag-1-bottom.png")
    capture(hwnd, bottom)
    print(f"向下滚到底：与基线差异 {diff(base, bottom):.3f}")

    # 向上滚 3 格，**立刻**抓图
    wheel_raw(hwnd, cx, cy, 3, settle=0.0)
    immediate = os.path.join(OUT, "diag-2-immediate.png")
    capture(hwnd, immediate)

    # 再等 1.2s 抓图，看是否被拽回
    time.sleep(1.2)
    settled = os.path.join(OUT, "diag-3-settled.png")
    capture(hwnd, settled)

    d_imm = diff(bottom, immediate)
    d_set = diff(bottom, settled)
    print(f"向上滚 3 格 → 立刻截图差异 {d_imm:.3f}")
    print(f"             → 1.2s 后差异   {d_set:.3f}")

    if d_imm < 0.005 and d_set < 0.005:
        print("\n判定：B —— 滚轮事件没有effect（不是被抢回去）")
    elif d_imm >= 0.005 and d_set < 0.005:
        print("\n判定：A —— 滚轮生效了，但被自动贴底拽回原位")
    elif d_set >= 0.005:
        print("\n判定：正常滚动，未被拽回（本次未复现）")

    # 额外：再看一次"再滚一次能不能动"（排除一次性事件吞吐问题）
    wheel_raw(hwnd, cx, cy, 3, settle=0.6)
    again = os.path.join(OUT, "diag-4-again.png")
    capture(hwnd, again)
    print(f"再向上滚 3 格并等 0.6s → 差异 {diff(settled, again):.3f}")

    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
    return 0


if __name__ == "__main__":
    if DISABLED:
        print("⏸  本脚本已屏蔽，未执行任何操作（不启动程序、不动鼠标）。")
        print("   原因：本脚本注入滚轮消息并连拍截图，会干扰真实鼠标。")
        print("         用户要求「测试页面滚动会直接攻击我的鼠标」，故默认关闭。")
        print("   需启用：把 diag_scroll_after_busy.py 里的 DISABLED 改为 False。")
        sys.exit(0)
    sys.exit(main())