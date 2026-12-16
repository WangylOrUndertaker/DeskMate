#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-970：不依赖鼠标输入的确定性验收。

── 为什么要单独一套 ────────────────────────────────────────────────
本轮做到一半发现：**PostMessage 滚轮在这个环境里整体失效了**。
证据是拿 **未改动的 HEAD 基线** 重新构建去测，同样 0.0000——
所以不是本次改动的回归，而是环境不再接受注入的滚轮消息
（之前同样代码能滚出 0.99，说明是环境/桌面会话状态变了）。

在这种前提下，绝不能拿"滚轮测不出来"当"功能坏了"，
也不能反过来当"功能好了"。**测不了就不测，但要测那些能测的**：
  · 布局/文案/选中态 —— 截图可证
  · 无时间待办是否建得成、是否被塞假时间、是否误报逾期 —— IPC 可证
  · 菜单是否弹出、有几项 —— 截图可证
这些恰好覆盖本轮改动的绝大部分风险面。

用法：python tools/test/verify_t970_ipc.py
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


def send(cmd, arg=""):
    line = f"{cmd} {arg}".strip() if arg else cmd
    try:
        return ipc(line, timeout=30.0) or {}
    except Exception as exc:                              # noqa: BLE001
        print(f"    [ipc 异常] {line[:50]} → {exc}")
        return {}


user32 = ctypes.WinDLL("user32", use_last_error=True)


class POINT(ctypes.Structure):
    _fields_ = [("x", wintypes.LONG), ("y", wintypes.LONG)]


class RECT(ctypes.Structure):
    _fields_ = [("left", wintypes.LONG), ("top", wintypes.LONG),
                ("right", wintypes.LONG), ("bottom", wintypes.LONG)]


def client_offset(hwnd):
    r = RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(r))
    pt = POINT(0, 0)
    user32.ClientToScreen(hwnd, ctypes.byref(pt))
    return pt.x - r.left, pt.y - r.top


def lp(x, y):
    return ((y & 0xFFFF) << 16) | (x & 0xFFFF)


def cursor_pos():
    pt = POINT()
    user32.GetCursorPos(ctypes.byref(pt))
    return pt.x, pt.y


def is_foreground(hwnd):
    """本进程的窗口是否是前台窗口。

    用来判断"画面变了"是产品自己动的，还是用户在外面操作。
    """
    return user32.GetForegroundWindow() == hwnd


class HumanGuard:
    """检测"这段时间里用户有没有在动手"。

    ── 为什么必须有它（真实误报）────────────────────────────────
    第 4 项「静置时不自动位移」的判据是"两张截图相同"。有一次它报了
    0.1236 失败，我按产品缺陷去查——**实际是用户自己划了一下页面**。
    用户原话：「那是我手动划的」。

    这个误报的危害不只是浪费排查时间：它把**用户的正常操作**记成
    **产品缺陷**，方向完全反了。而只要用户一边看一边动鼠标，
    任何"静置比对"都会随机变红——判据就废了。

    ── 判断顺序很关键（第一版写反了）──────────────────────────
    ❌ 先看用户动没动、再决定要不要信画面：实测光标只因手放在鼠标上
       抖了 6px、画面 0.0000 完全没变，却被判成"样本受干扰"。
       **画面没变就是没变**，这时候管用户在干什么？
    ✅ 先看画面变没变；**只有变了才需要问"是谁动的"**：
         画面没变            → 通过（与本类无关）
         画面变了 + 环境静    → 失败（确实是程序自己动的）
         画面变了 + 用户在动  → 跳过（不能归因，也不该记成缺陷）

    光标容差 8px：人手搭在鼠标上的自然抖动实测可达 6px，它不构成"操作"。
    """

    TOLERANCE = 8

    def __init__(self, hwnd):
        self.hwnd = hwnd
        self.samples = []

    def mark(self):
        self.samples.append((cursor_pos(), is_foreground(self.hwnd)))

    def disturbed(self):
        """(是否受干扰, 原因)。只在画面确实变了时才该被调用。"""
        if not self.samples:
            return False, ""
        x0, y0 = self.samples[0][0]
        for (x, y), fg in self.samples[1:]:
            if abs(x - x0) > self.TOLERANCE or abs(y - y0) > self.TOLERANCE:
                return True, f"光标从 ({x0},{y0}) 移到 ({x},{y})"
        if not all(fg for _, fg in self.samples):
            return True, "窗口中途失去前台焦点"
        return False, ""


def click(hwnd, x, y, right=False):
    user32.PostMessageW(hwnd, 0x0200, 0, lp(x, y))
    time.sleep(0.18)
    if right:
        user32.PostMessageW(hwnd, 0x0204, 0x0002, lp(x, y))
        time.sleep(0.10)
        user32.PostMessageW(hwnd, 0x0205, 0, lp(x, y))
    else:
        user32.PostMessageW(hwnd, 0x0201, 0x0001, lp(x, y))
        time.sleep(0.10)
        user32.PostMessageW(hwnd, 0x0202, 0, lp(x, y))
    time.sleep(0.85)


def type_text(hwnd, text):
    for ch in text:
        user32.PostMessageW(hwnd, 0x0102, ord(ch), 1)     # WM_CHAR
        time.sleep(0.03)


def press_enter(hwnd):
    user32.PostMessageW(hwnd, 0x0100, 0x0D, 0x001C0001)
    time.sleep(0.06)
    user32.PostMessageW(hwnd, 0x0101, 0x0D, 0xC01C0001)
    time.sleep(0.8)


def cur_page():
    st = send("status")
    return ((st.get("status") or {}).get("shell") or {}).get("page", "")


def goto(page, tries=3):
    """切到指定页并**确认真的到了**，返回当前页名。

    ⚠ 为什么要有重试和返回值：原先只发命令、不看结果，于是发生过两次
      「脚本以为在待办页、实际停在对话页」——输入打进了聊天框、
      选中态比对做在对话页上，结论全是假的。
      切页命令走命名管道本身是同步的，但 `setCurrentPage` 之后
      QML 侧的 `StackLayout` 换页、页面 `Component.onCompleted` 都还要一帧，
      读 `status` 太早会拿到旧值。所以重试**是等它追上，不是掩盖失败**；
      重试用完仍不对，就把真实页名返回给调用方去判定。
    """
    # T-970：待办页也有了确定入口（open-todo），不再依赖点击导航
    cmd = {"chat": "open-chat", "settings": "open-settings",
           "features": "open-features", "todo": "open-todo"}.get(page)
    if not cmd:
        return cur_page()
    now = ""
    for _ in range(tries):
        send(cmd)
        time.sleep(1.0)
        now = cur_page()
        if now == page:
            return now
    return now


def shot(hwnd, name):
    p = os.path.join(OUT, name)
    capture(hwnd, p)
    return p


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
        print("❌ IPC 不通")
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
        return 3

    fails, skipped = [], []

    # ══ 1. 无时间待办（用户：有时间就写时间，没有时间就不管它）═══════
    print("\n── 1. 待办新增：时间可选 ──")
    _p = goto("todo")
    if _p != "todo":
        # 这一段大半靠 IPC（与页面无关），但「选中态」必须看着待办页才成立，
        # 所以进不了待办页时**如实记一条**，而不是默默继续。
        fails.append(f"1 未能进入待办页（当前 {_p!r}）—— 选中态无法验")
    else:
        print("  （已在待办页）")

    old = send("todo-list").get("todos") or []
    print(f"  现有 {len(old)} 条，先清理")
    for t in old:
        send("todo-remove", t.get("id", ""))
    time.sleep(0.6)
    print(f"  清理后 {len(send('todo-list').get('todos') or [])} 条")

    # 走 todo-add-text：与待办页输入框**完全同一条**解析链路
    # （appShell->addTodoFromText）。不用注入鼠标点输入框——
    # 那个在本环境不稳定，会让结论不可信。
    cases = [
        ("整理发票", False, "无时间 → 应建成无期限"),
        ("买牛奶", False, "无时间 → 应建成无期限"),
        ("20分钟后开会", True, "有时间 → 必须保留时间"),
        ("明天九点交周报", True, "有时间 → 必须保留时间"),
    ]
    for text, want_due, note in cases:
        r = send("todo-add-text", text)
        ok = r.get("ok")
        print(f"  {text!r:16s} ok={ok}  （{note}）")
        if not ok:
            fails.append(f"1 {text!r} 建不出来：{r.get('error')}")

    time.sleep(0.6)
    lst = send("todo-list").get("todos") or []
    print(f"  建成 {len(lst)} 条：")
    for t in lst:
        due = t.get("dueAt") or ""
        print(f"    {t.get('title')!r:14s} dueAt={due!r}")

    # 关键判据：说了时间的必须留时间；没说时间的必须为空。
    # ⚠ 这一条是本轮最容易做错的地方：放开"无时间"限制时，
    #   第一版把有时间的也吞成了无期限（比原 bug 更糟），
    #   所以两侧都要断言，不能只测"能建出来"。
    by_title = {t.get("title"): (t.get("dueAt") or "") for t in lst}
    for text, want_due, _ in cases:
        # 标题可能被抽干净（"明天九点交周报"→"交周报"），按子串找
        hit = [v for k, v in by_title.items() if k and k in text]
        if not hit:
            fails.append(f"1 {text!r} 建成后找不到对应条目")
            continue
        has_due = bool(hit[0].strip())
        if has_due != want_due:
            fails.append(f"1 {text!r} 的时间处理错误："
                         f"期望{'有' if want_due else '无'}时间，实际 {hit[0]!r}")
    if not any("时间处理错误" in f for f in fails):
        print("  ✅ 有时间的保留、没时间的为空")

    # 重复提醒必须反问，不能静默建成（否则用户以为"每天都响"）
    r = send("todo-add-text", "每天早上跑步")
    if r.get("ok"):
        fails.append("1 重复提醒被静默建成一次性待办（应反问）")
    else:
        print(f"  ✅ 重复提醒会反问：{(r.get('error') or '')[:36]}…")

    # 无期限待办不得被当成已逾期 → 不该弹提醒
    rem = send("status").get("status", {}).get("reminder", {}) or {}
    print(f"  reminder.visible = {rem.get('visible')}")
    if rem.get("visible"):
        fails.append("1 无期限待办被误判为逾期并弹了提醒")
    else:
        print("  ✅ 未误报逾期")

    # ══ 2. 待办全选选中态 ═══════════════════════════════════════
    print("\n── 2. 全选选中态 ──")
    for i in range(1, 7):
        send("todo-add", f"验收待办 {i:02d} | +{3600000 + i * 600000}")
    time.sleep(1.0)
    print(f"  待办数 = {len(send('todo-list').get('todos') or [])}")

    before = shot(hwnd, "t970i-2-before.png")
    # 顶部工具条：截图实测「管理」在 x≈1025、y≈57（截图坐标），
    # 客户区 = 减去 (dx,dy)。先点管理进入多选态，再点「全选」。
    # 全选按钮出现在管理左侧（工具条右对齐，依次 管理 / 全选 / 删除所选）。
    click(hwnd, 1025 - dx, 57 - dy)              # 管理
    time.sleep(0.3)
    click(hwnd, 940 - dx, 57 - dy)               # 全选
    time.sleep(0.9)
    after = shot(hwnd, "t970i-2-selected.png")
    d = pixel_diff(before, after)
    print(f"  全选前后画面变化 {describe(d)}")
    if d is None:
        skipped.append("2 截图无效")
    elif d < 0.01:
        fails.append("2 全选后列表没有可见选中态")
    else:
        print("  ✅ 选中态可见")

    # ══ 3. 右键菜单两项 + 位置 ══════════════════════════════════
    print("\n── 3. 对话页右键菜单 ──")
    _p = goto("chat")
    if _p != "chat":
        fails.append(f"3 未能进入对话页（当前 {_p!r}）—— 右键菜单无法验")
    for i in range(1, 10):
        role = "user" if i % 2 == 1 else "assistant"
        send("conv-inject", f"{role} | 第 {i} 条：右键菜单验收。")
    time.sleep(1.0)
    b = shot(hwnd, "t970i-3-before.png")
    # 空白处右键（内容区右侧，避开气泡）
    click(hwnd, int(w * 0.92) - dx, int(h * 0.25) - dy, right=True)
    m = shot(hwnd, "t970i-3-menu.png")
    dm = pixel_diff(b, m)
    print(f"  空白处右键 → 画面变化 {describe(dm)}")

    # 判据标定（实测，不是估的）：
    #   菜单 132x78 占全窗 132*78/(1096*799) ≈ 1.2% 面积，
    #   但它遮住的多是空白聊天区（同色），真正变色的像素更少——
    #   实测菜单弹出 = 0.0051，静置噪动 = 0.0000。
    #   两者差两个数量级，所以阈值取 0.002 足够安全：
    #   既远高于噪动，也不会因为"遮住的恰好是同色背景"而漏判。
    # ⚠ 早先把阈值定成 0.008（按面积算的），结果菜单明明弹了却判失败——
    #   阈值靠算不靠测，就会这样误杀。
    if dm is None:
        skipped.append("3 截图无效")
    elif dm < 0.002:
        fails.append("3 空白处右键没有弹出菜单")
    else:
        print("  ✅ 空白处能弹出菜单")
        # 再验：菜单第一项是「置底」，点击后应回到列表底部。
        # 菜单 x/y 会被夹进窗口，按 ChatPage.popupAt 的夹取规则算位置。
        mw, mh = 132, 78
        click_x = int(w * 0.92) - dx
        click_y = int(h * 0.25) - dy
        mx = max(4, min(click_x, (w - dx) - mw - 4))
        my = max(4, min(click_y, (h - dy) - mh - 4))
        click(hwnd, mx + mw // 2, my + 6 + 16)      # 首项「置底」
        time.sleep(1.2)
        j = shot(hwnd, "t970i-3-jumped.png")

        # ── 关于"置底是否真的滚到底"，本脚本**不下断言**，只报观察 ──
        # 原因（很重要，别把它当成"没测"）：
        #   要验证置底，前提是列表处于**非底部**；而把列表弄到非底部
        #   只能靠滚轮，而滚轮注入在这个环境里已经整体失效——
        #   用**未改动的 HEAD 基线**重建也同样是 0.0000（实测过），
        #   所以是环境限制，不是本次改动的回归。
        #   在没有"非底部"前提时，任何"点置底前后的画面差"都无法区分
        #   "置底生效"与"只是菜单关了"——第一版就是这么误判成通过的
        #   （截图证明列表纹丝不动）。
        #   与其编一个看着像通过的判据，不如如实标注：这一项不由此脚本断言。
        dj = pixel_diff(b, j)
        print(f"  点「置底」后与右键前相比：{describe(dj)}"
              f"  （本环境滚轮不可用，置底效果不作为判据）")
        if dj is None:
            skipped.append("3 置底（截图无效）")
        else:
            skipped.append("3 置底是否滚到底（需滚轮制造非底部，本环境不支持）")

    # ══ 4. 设置页：滚到顶后不自己下滑 ═══════════════════════════
    #
    # ⚠ 这条判据有一个真实的误报来源：**用户自己划页面**。
    #   已经踩过——报 0.1236「仍在自动位移」，用户回「那是我手动划的」。
    #   所以先确认这段窗口期内环境是静的（光标没动、窗口在前台），
    #   环境不静就报「跳过（样本受干扰）」，不计失败也不计通过。
    print("\n── 4. 设置页静置稳定性 ──")
    page_now = goto("settings")
    if page_now != "settings":
        fails.append(f"4 未能进入设置页（当前 {page_now!r}）—— 在错的页面上验收无意义")
        page_now = None
    if page_now == "settings":
        guard = HumanGuard(hwnd)
        time.sleep(3.0)              # 等内容高度异步稳定
        guard.mark()
        s0 = shot(hwnd, "t970i-4-a.png")
        time.sleep(2.5)
        guard.mark()
        s1 = shot(hwnd, "t970i-4-b.png")
        time.sleep(2.5)
        guard.mark()
        s2 = shot(hwnd, "t970i-4-c.png")
        d01 = pixel_diff(s0, s1)
        d12 = pixel_diff(s1, s2)
        worst = max(d01, d12) if (d01 is not None and d12 is not None) else None
        print(f"  静置 0→2.5s {describe(d01)} / 2.5→5s {describe(d12)}")
        if worst is None:
            skipped.append("4 截图无效")
        elif worst < 0.01:
            # 画面没变就是没变——这时候不用管用户在不在动鼠标。
            print("  ✅ 静置时不自动位移")
        else:
            # 画面变了，才需要归因：是程序动的，还是用户动的？
            noisy, why = guard.disturbed()
            if noisy:
                skipped.append(f"4 静置比对（画面变了但样本受干扰：{why}，"
                               f"用户操作不算缺陷）")
            else:
                fails.append(f"4 设置页静置时仍在自动位移（{worst:.4f}）")

    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)

    print("\n" + "=" * 52)
    if fails:
        print("❌ 失败：")
        for f in fails:
            print(f"   · {f}")
    if skipped:
        print("⚠ 跳过：")
        for s in skipped:
            print(f"   · {s}")
    if not fails:
        print("✅ 通过" + (f"（{len(skipped)} 项跳过）" if skipped else ""))
    print("截图 build-ninja/shots/t970i-*.png")
    return 0 if not fails else 1


if __name__ == "__main__":
    sys.exit(main())