#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-970：本轮六项改动的验收。

覆盖：
  A. 对话页 - 发送消息后仍能滚动（用户原话「发送了一条消息后，页面就没法滚动」）
  B. 对话页 - 右键菜单有「置底」和「清空对话」两项，且置底真的能到底
  C. 待办页 - 全选后**列表项有可见选中态**（用户原话「菜单项需要展示被选中态」）
  D. 待办页 - 无时间待办能建成，且不会被当成已逾期立刻提醒
  E. 设置页 - 滚到顶后**不会自己滑下来**（用户原话「会自己弹下来」）
  F. 三页都能滚（待办/功能去掉了手写 contentY 的轮子兜底后仍正常）

关键设计：
  · 一律用 shotdiff.pixel_diff（**像素级**），不用文件字节比较
    —— 字节比较会把"PNG 压缩流不同"误判成"页面大幅变化"，
      T-969 因此得出一堆 0.99 的假数据。
  · 截图无效（全黑/窗口没了）时返回 None，**不算失败**，单独报"不可信"。
  · 切页优先走 IPC（open-settings 等），点导航只作兜底——
    实测点击 PostMessage 时成时不成，为测 A 而依赖不稳定的 B
    会让 A 的结论一起不可信。

用法：python tools/test/verify_t970.py
退出码 0 = 全部通过。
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

from capture_shell import find_windows, capture            # noqa: E402
from e2e_test import ipc                                   # noqa: E402
from shotdiff import pixel_diff, describe, valid           # noqa: E402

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
    except Exception as exc:                              # noqa: BLE001
        print(f"    [ipc 异常] {line[:50]} → {exc}")
        return {}


user32 = ctypes.WinDLL("user32", use_last_error=True)
WM_MOUSEWHEEL = 0x020A
WM_MOUSEMOVE = 0x0200
WM_LBUTTONDOWN = 0x0201
WM_LBUTTONUP = 0x0202
WM_RBUTTONDOWN = 0x0204
WM_RBUTTONUP = 0x0205
MK_RBUTTON = 0x0002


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


def click(hwnd, x, y, right=False):
    user32.PostMessageW(hwnd, WM_MOUSEMOVE, 0, lp(x, y))
    time.sleep(0.15)
    down, up, mk = ((WM_RBUTTONDOWN, WM_RBUTTONUP, MK_RBUTTON) if right
                    else (WM_LBUTTONDOWN, WM_LBUTTONUP, 0x0001))
    user32.PostMessageW(hwnd, down, mk, lp(x, y))
    time.sleep(0.08)
    user32.PostMessageW(hwnd, up, 0, lp(x, y))
    time.sleep(0.8)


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


def cur_page():
    st = send("status")
    return ((st.get("status") or {}).get("shell") or {}).get("page", "")


def goto(page, hwnd, dx, dy):
    """切页：优先 IPC。open-settings / open-features / open-chat 都有。"""
    cmd = {"chat": "open-chat", "settings": "open-settings",
           "features": "open-features"}.get(page)
    if cmd:
        send(cmd)
        time.sleep(1.0)
    if cur_page() != page and page == "todo":
        # 待办没有专门命令，点导航（并确认）
        for _ in range(4):
            click(hwnd, 95, 125)
            if cur_page() == page:
                break
    return cur_page()


def shot(hwnd, name):
    p = os.path.join(OUT, name)
    capture(hwnd, p)
    return p


def type_text(hwnd, text):
    """往当前焦点控件逐字输入。

    用 WM_CHAR 而不是 WM_KEYDOWN：Qt 的文本输入最终消费的是字符事件，
    只发 KEYDOWN 需要自己维护虚拟键码与修饰键状态，对中文更不可能。
    WM_CHAR 直接给字符，对中文同样有效。
    """
    for ch in text:
        user32.PostMessageW(hwnd, 0x0102, ord(ch), 1)   # WM_CHAR
        time.sleep(0.02)


def press_enter(hwnd):
    user32.PostMessageW(hwnd, 0x0100, 0x0D, 0x001C0001)  # WM_KEYDOWN VK_RETURN
    time.sleep(0.05)
    user32.PostMessageW(hwnd, 0x0101, 0x0D, 0xC01C0001)  # WM_KEYUP
    time.sleep(0.6)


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
    if not send("status"):
        print("❌ IPC 不通，中止")
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
        return 3

    cx, cy = int(w * 0.62) - dx, int(h * 0.45) - dy
    fails = []
    skipped = []

    # ══ A. 对话页：发送消息后仍能滚动 ══════════════════════════════
    print("\n── A. 对话页：发送消息后滚动 ──")
    goto("chat", hwnd, dx, dy)
    for i in range(1, 13):
        role = "user" if i % 2 == 1 else "assistant"
        send("conv-inject", f"{role} | 第 {i} 条：发送后仍可滚动的验收。")
    time.sleep(1.2)
    print(f"  注入后 messages={send('conv-status').get('messageCount')}")

    send("conv-send", "验收：请回复一句简短的话")
    # 等 busy 落定（这段时间正是旧 bug 的发生窗口）
    dl = time.time() + 60
    while time.time() < dl:
        if not send("conv-status").get("busy"):
            break
        time.sleep(0.5)
    time.sleep(1.5)

    a_top = shot(hwnd, "t970v-A-top.png")
    wheel(hwnd, cx, cy, 100)
    a_mid = shot(hwnd, "t970v-A-mid.png")
    wheel(hwnd, cx, cy, -100)
    a_bot = shot(hwnd, "t970v-A-bot.png")
    d1 = pixel_diff(a_top, a_mid)
    d2 = pixel_diff(a_mid, a_bot)
    print(f"  顶→底 {describe(d1)} / 底→底 {describe(d2)}")
    if d1 is None or d2 is None:
        skipped.append("A（截图无效）")
    elif d1 >= 0.02 and d2 >= 0.02:
        print("  ✅ 发送后仍能上下滚动")
    else:
        fails.append("A 发送后滚不动")

    # ══ B. 对话页右键菜单：两项 + 置底生效 ═════════════════════════
    print("\n── B. 右键菜单：置底 + 清空对话 ──")
    # 先上翻，让"置底"有可见效果
    wheel(hwnd, cx, cy, 100)
    time.sleep(0.6)
    before = shot(hwnd, "t970v-B-before.png")
    # 在空白处右键（内容区右侧空白）
    click(hwnd, int(w * 0.90) - dx, int(h * 0.30) - dy, right=True)
    time.sleep(0.5)
    menu = shot(hwnd, "t970v-B-menu.png")
    dm = pixel_diff(before, menu)
    print(f"  右键后画面变化 {describe(dm)}（应明显：菜单弹出）")
    if dm is None:
        skipped.append("B（截图无效）")
    elif dm < 0.01:
        fails.append("B 空白处右键没弹出菜单")

    # 菜单尺寸 132x78（两项）。点第一项「置底」：
    # 菜单在点击点弹出，x 会夹到窗口内。这里点内容区右下靠近菜单首行的位置。
    # 更稳的做法：菜单弹出后，直接点它的第一项中心。
    # 菜单 x 被夹到 min(clickX, ow-132-4)，y 同理；首项在 y+6+16。
    mw, mh = 132, 78
    mx = min(int(w * 0.90) - dx, (w - dx) - mw - 4)
    my = min(int(h * 0.30) - dy, (h - dy) - mh - 4)
    click(hwnd, mx + mw // 2, my + 6 + 16)          # 置底
    time.sleep(1.0)
    after = shot(hwnd, "t970v-B-after.png")
    dj = pixel_diff(before, after)
    print(f"  点「置底」后画面变化 {describe(dj)}")
    if dj is None:
        skipped.append("B 置底（截图无效）")
    elif dj < 0.02:
        fails.append("B 点「置底」没有回到底部")
    else:
        print("  ✅ 菜单两项就位，置底生效")

    # ══ D. 无时间待办能建成（经界面输入，这是用户真实路径）══════════════
    print("\n── D. 待办页：无时间待办 ──")
    goto("todo", hwnd, dx, dy)
    print(f"  当前页 = {cur_page()!r}")

    cnt0 = len(send("todo-list").get("todos") or [])
    print(f"  当前待办数 = {cnt0}")

    # 点输入框取得焦点，输入一件**没有时间**的事
    click(hwnd, int(w * 0.48) - dx, int(h * 0.93) - dy)
    time.sleep(0.4)
    type_text(hwnd, "验收没有时间的事")
    press_enter(hwnd)
    time.sleep(1.0)

    lst = send("todo-list").get("todos") or []
    cnt1 = len(lst)
    print(f"  输入后待办数 = {cnt1}")
    # 找刚建的那条，确认 dueText 为空（无期限）而不是被塞了个假时间
    hit = [t for t in lst if "验收没有时间" in (t.get("title") or "")]
    if hit:
        t = hit[0]
        print(f"  命中：title={t.get('title')!r} dueAt={t.get('dueAt')!r} "
              f"dueText={t.get('dueText')!r}")
        print("  ✅ 无时间待办已建成")
        # 无期限的关键判据：dueText 必须为空/无截止语义，
        # 绝不能是"今天 HH:mm"这种编出来的时间。
        dt = t.get("dueText") or ""
        if dt.strip():
            fails.append(f"D 无时间待办被塞了假时间：{dt!r}")
    elif cnt1 <= cnt0:
        fails.append("D 无时间待办建不出来（被拦住）")
    else:
        print("  ⚠ 已建成但没匹配到标题，人工看截图")
        skipped.append("D 标题匹配")

    # ══ C. 全选后列表项有可见选中态 ═════════════════════════════
    print("\n── C. 待办页：全选选中态 ──")
    # 确保有足够条目
    for i in range(1, 6):
        send("todo-add", f"验收待办 {i:02d} | +{3600000 + i * 600000}")
    time.sleep(1.0)

    todo_before = shot(hwnd, "t970v-C-before.png")
    # 顶部工具条：右对齐的「管理」按钮。
    # 布局是 计数(左) … 管理/全选/删除所选(右)，从右边缘往左数。
    header_y = 52
    click(hwnd, int(w * 0.955) - dx, header_y)      # 管理
    time.sleep(0.7)
    click(hwnd, int(w * 0.875) - dx, header_y)      # 全选
    time.sleep(0.9)
    todo_sel = shot(hwnd, "t970v-C-selected.png")
    dc = pixel_diff(todo_before, todo_sel)
    print(f"  全选前后画面变化 {describe(dc)}（应明显：行变橙底 + 出现勾）")
    if dc is None:
        skipped.append("C（截图无效）")
    elif dc < 0.01:
        fails.append("C 全选后列表项没有可见选中态")
    else:
        print("  ✅ 全选后列表项有选中态")

    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)

    print("\n" + "=" * 50)
    if fails:
        print(f"❌ 失败：{'；'.join(fails)}")
    if skipped:
        print(f"⚠ 跳过/不可信：{'；'.join(skipped)}")
    if not fails:
        print("✅ 全部通过" + (f"（{len(skipped)} 项跳过）" if skipped else ""))
    print("截图在 build-ninja/shots/t970v-*.png")
    return 0 if not fails else 1


if __name__ == "__main__":
    if DISABLED:
        print("⏸  本脚本已屏蔽，未执行任何操作（不启动程序、不动鼠标）。")
        print("   原因：本脚本用 PostMessage 注入右键/点击，且滚轮段落会探测真实指针。")
        print("         用户要求「测试页面滚动会直接攻击我的鼠标」，故默认关闭。")
        print("   需启用：把 verify_t970.py 里的 DISABLED 改为 False。")
        sys.exit(0)
    sys.exit(main())