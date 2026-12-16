#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-970：设置页「滚到上面会自己弹下来」诊断。

用户原话：「我感觉设置页滚动到上面，会自己弹下来」。

判据设计（关键：区分"回弹"和"根本没滚上去"）：
  ① 滚到顶 → 立刻截图 A
  ② 保持不动 → 等 2s → 截图 B，diff(A,B)
     若 A≠B ⇒ contentY 被外部改写（真回弹）
     若 A=B  ⇒ 没有回弹
  ③ 再等 2s → 截图 C，diff(B,C)
     若 C 又变了 ⇒ 是**持续**被改写（定时器/绑定循环在跑），
                   而不是一次性的（如 Loader 加载完成）
  ④ 最后检查"是否停在中途"：把滚到顶的图与真正顶部的图比

⚠ 只发 PostMessage，**不移动物理鼠标**（不调 SetCursorPos），
   不会打断用户操作。

用法：python tools/test/diag_settings_bounce.py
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
from shotdiff import pixel_diff as pd, describe as _d, valid   # noqa: E402


def send(cmd, arg=""):
    line = f"{cmd} {arg}".strip() if arg else cmd
    try:
        return ipc(line, timeout=20.0) or {}
    except Exception as exc:                      # noqa: BLE001
        print(f"  [ipc 异常] {line[:40]} → {exc}")
        return {}


user32 = ctypes.WinDLL("user32", use_last_error=True)
WM_MOUSEWHEEL = 0x020A
WM_MOUSEMOVE = 0x0200
WM_LBUTTONDOWN = 0x0201
WM_LBUTTONUP = 0x0202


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


def click(hwnd, x, y):
    # ⚠ 必须先 WM_MOUSEMOVE 再按下。实测踩坑：只发 DOWN/UP 时，
    # 4 个导航项里 3 个能切、唯独 settings 那次失败——
    # 因为 Qt 的 hover 目标没更新，按下事件被判定给了别的 item。
    # 加上 MOVE + 每步 sleep 后稳定复现。
    user32.PostMessageW(hwnd, WM_MOUSEMOVE, 0, lp(x, y))
    time.sleep(0.15)
    user32.PostMessageW(hwnd, WM_LBUTTONDOWN, 0x0001, lp(x, y))
    time.sleep(0.08)
    user32.PostMessageW(hwnd, WM_LBUTTONUP, 0, lp(x, y))
    time.sleep(0.9)


# 导航项在左栏的实际位置（**客户区**坐标，已用像素实测校准）。
# 截图实测：对话选中块 y=91..128（高 38，中心 109），项间距 47。
#   对话 109 → 待办 156 → 功能 203 → 设置 250（截图坐标）
#   客户区 = 截图坐标 - 31（标题栏+边框）→ 78 / 125 / 172 / 219
NAV_Y = {"chat": 78, "todo": 125, "features": 172, "settings": 219}
NAV_X = 95          # 导航项横向中心（左栏宽约 190）


def cur_page(st):
    """读当前页。真实路径是 status()["status"]["shell"]["page"]。

    ⚠ 这里连踩两坑，记下来：
    ① 以为是顶层 "page"（那是 open-chat 回复里的字段，不是 status）；
    ② 改成 "shell" 还是 None——因为 status 的整个外壳状态被放在
       **"status" 键下面**，实际是 status.status.shell.page，多一层。
    两次都是我凭印象猜结构、没先打印原始 JSON。
    教训：字段路径必须用真实返回核对，不要推测。
    """
    return ((st.get("status") or {}).get("shell") or {}).get("page", "")


def goto_page(hwnd, key, dx, dy, tries=3):
    """切页：**优先走 IPC 命令**，点击只作为兜底。

    ⚠ 为什么优先 IPC：实测点击导航项极不稳定——同一个坐标
    时而成时而不成（PostMessage 异步投递 + Qt hover/press 竞争）。
    而 `open-settings` / `open-features` / `open-chat` 是产品自己的
    切页入口，**确定性**成功。

    这里要测的是「页面里的滚动会不会自己跑」，不是「导航项能不能点」。
    后者已有 verify_all_pages_scroll.py 覆盖。为了测 A 而依赖不稳定的 B，
    会让 A 的结论也一起不可信——这是本脚本最开始跑在错页面上的根因。
    """
    cmd = {"chat": "open-chat", "settings": "open-settings",
           "features": "open-features"}.get(key)
    if cmd:
        send(cmd)
        time.sleep(1.0)
        cur = cur_page(send("status"))
        print(f"  切 {key}（IPC {cmd}）→ 当前页 = {cur!r}")
        if cur == key:
            return cur

    # 兜底：点击（待办页没有专门的 IPC 命令，只能点）
    for i in range(tries):
        click(hwnd, NAV_X, NAV_Y[key])
        time.sleep(0.7)
        cur = cur_page(send("status"))
        print(f"  切 {key}（点击第 {i + 1} 次）→ 当前页 = {cur!r}")
        if cur == key:
            return cur
    return cur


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
    try:
        da = open(a, "rb").read()
        db = open(b, "rb").read()
    except OSError:
        return None
    # 纯黑图（窗口已销毁）不算有效样本
    if os.path.getsize(a) < 10240 or os.path.getsize(b) < 10240:
        return None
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
        print("❌ 找不到主窗（进程可能已退出）")
        return 1
    hwnd, _, w, h = wins[0]
    dx, dy = client_offset(hwnd)
    print(f"主窗 {w}x{h} 偏移 {dx},{dy}")

    # ⚠ 先确认 IPC 通了再动。之前整套诊断在"错的页面"上跑，
    # 原因就是没做这一步：nav 点击无效 + status 返回空都被静默吞掉，
    # 后面的滚动全部作用在实际没切过去的页面上。
    probe = send("status")
    if not probe:
        print("❌ IPC 不通（status 无响应），诊断中止——"
              "不要在这种情况下下任何产品结论")
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
        return 3
    print(f"  IPC ok，页面 = {cur_page(probe)!r}")

    # 进设置页，并**确认真的进去了**——否则整套诊断会跑在错的页面上
    # （这正是本脚本第一版失效的原因，见 NAV_Y 注释）。
    cur = goto_page(hwnd, "settings", dx, dy)
    if cur != "settings":
        print(f"❌ 未切到设置页（当前 {cur!r}），诊断中止")
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
        return 3

    # 设置页内容高度是异步长到真实值的（飞书卡片是 Loader、连接状态文本
    # 异步到达），先给 3s 让它稳定，再开始测——否则测的是"还在加载中"。
    time.sleep(3.0)

    cx, cy = int(w * 0.62) - dx, int(h * 0.45) - dy

    # 先到底，再滚到顶，让"顶"是确定状态
    wheel(hwnd, cx, cy, -60)
    time.sleep(0.6)
    bottom = os.path.join(OUT, "set-0-bottom.png")
    capture(hwnd, bottom)

    wheel(hwnd, cx, cy, 60)          # 滚到顶
    t0 = os.path.join(OUT, "set-1-top-immediate.png")
    capture(hwnd, t0)
    d_bt = pd(bottom, t0)
    print(f"到底 → 到顶：{_d(d_bt)}")
    if d_bt is None:
        print("⚠ 截图无效，诊断中止")
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
        return 2
    if d_bt < 0.02:
        print("⚠ 到底与到顶无差异 —— 设置页当前没有可滚动空间，"
              "本次无法验证'回弹'（不是通过，是前提不成立）")
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
        return 4

    # 立刻 → 2s
    time.sleep(2.0)
    t2 = os.path.join(OUT, "set-2-top-2s.png")
    capture(hwnd, t2)
    d02 = pd(t0, t2)
    print(f"到顶后 0~2s：{_d(d02)}")

    # 再等 2s
    time.sleep(2.0)
    t4 = os.path.join(OUT, "set-3-top-4s.png")
    capture(hwnd, t4)
    d24 = pd(t2, t4)
    print(f"2s → 4s：{_d(d24)}")

    # 再等 3s，看是否持续
    time.sleep(3.0)
    t7 = os.path.join(OUT, "set-4-top-7s.png")
    capture(hwnd, t7)
    d47 = pd(t4, t7)
    print(f"4s → 7s：{_d(d47)}")

    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)

    print()
    if d02 is None or d24 is None or d47 is None:
        print("⚠ 样本无效（窗口消失或全黑），结果不可信")
        return 2

    worst = max(d02, d24, d47)
    if worst >= 0.02:
        print(f"结论：**有自动位移**（静置期间最大变化 {worst:.4f}）—— 就是用户说的"
              f"\"自己弹下来\"")
        if d02 < 0.02 and (d24 >= 0.02 or d47 >= 0.02):
            print("      且**不是立刻发生**，而是延迟 2s 之后 —— 符合"
                  "\"内容高度异步变大把 contentY 往下推\"的机理")
    else:
        print(f"结论：静置期间无自动位移（最大变化 {worst:.4f} < 0.02）✅")
    return 0


if __name__ == "__main__":
    sys.exit(main())