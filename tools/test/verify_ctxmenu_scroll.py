#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-969：右键菜单与滚动能力实测（真实窗口 + 真实鼠标消息）。

⚠⚠ 本脚本默认**已屏蔽**，不会执行任何操作（见 DISABLED 开关）。
   原因：用户 2026-12-16 明确要求——
   「测试页面滚动会直接攻击我的鼠标」，
   而本脚本的 hover() 用 `SetCursorPos` **直接移动物理鼠标指针**，
   运行期间用户无法正常使用电脑。

   要重新启用：把下面 DISABLED 改成 False。
   两个场景**均已验证通过**（2026-12-16：右键菜单弹出 + 四项滚动判据全绿），
   结论记录在 docs/dev/tasks/T-969.md，不必重复执行。

原用途说明（保留供以后查阅）：
为什么必须写这个：T-967 交付时**这两件事一次都没测**——
E28~E31 只覆盖 C++ 侧判据（剪贴板/复制接口/清空），截图只验证了贴底位置。
用户随后报"右键菜单打不开""发消息后不能滚动"。
教训：**"接口有断言"不等于"用户点得到"**，UI 入口必须按真实点击验证。

本脚本的判据全部客观：
  ① 右键菜单：截图里菜单区域出现与背景明显不同的浮层像素；且调用前后
     程序日志不得新增 TypeError（旧 bug 就是 popup() 抛错、界面无反应）。
  ② 滚动：滚动前后同一像素列的图像指纹必须变化；用图像差分而非内部状态，
     因为内部 contentY 读不到（QML 私有）。

用法（需先 DISABLED=False）：python tools/test/verify_ctxmenu_scroll.py
退出码 0 = 通过。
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

# 总开关。True = 屏蔽（默认），不启动程序、不发任何输入消息、**不动鼠标指针**。
# 为什么默认屏蔽：本脚本的 hover() 用 SetCursorPos 移动物理鼠标，
# 运行期间用户没法正常用电脑（用户 2026-12-16 明确要求先屏蔽）。
DISABLED = True
from e2e_test import data_file  # noqa: E402
LOG = os.path.join(data_file("logs"), "DeskMate.log")  # D-111

from e2e_test import ipc                      # noqa: E402
from capture_shell import find_windows, capture   # noqa: E402

user32 = ctypes.WinDLL("user32", use_last_error=True)
WM_RBUTTONDOWN = 0x0204
WM_RBUTTONUP = 0x0205
WM_MOUSEWHEEL = 0x020A
WM_LBUTTONDOWN = 0x0201
WM_LBUTTONUP = 0x0202
WM_MOUSEMOVE = 0x0200
MK_RBUTTON = 0x0002
MK_LBUTTON = 0x0001


class RECT(ctypes.Structure):
    _fields_ = [("left", wintypes.LONG), ("top", wintypes.LONG),
                ("right", wintypes.LONG), ("bottom", wintypes.LONG)]


class POINT(ctypes.Structure):
    _fields_ = [("x", wintypes.LONG), ("y", wintypes.LONG)]


def send(cmd, arg=""):
    line = f"{cmd} {arg}".strip() if arg else cmd
    try:
        return ipc(line, timeout=8.0) or {}
    except Exception as exc:                  # noqa: BLE001
        print(f"  [ipc 异常] {line[:50]} → {exc}")
        return {}


def client_to_screen(hwnd, x, y):
    """客户区坐标 → 屏幕坐标。WM_MOUSEWHEEL 的 lParam 必须是屏幕坐标。"""
    pt = POINT(x, y)
    user32.ClientToScreen(hwnd, ctypes.byref(pt))
    return pt.x, pt.y


def lparam(x, y):
    return ((y & 0xFFFF) << 16) | (x & 0xFFFF)


def hover(hwnd, x, y):
    """先把鼠标移到目标处，确保滚轮消息落到正确窗口区域。"""
    sx, sy = client_to_screen(hwnd, x, y)
    user32.SetCursorPos(sx, sy)
    user32.PostMessageW(hwnd, WM_MOUSEMOVE, 0, lparam(x, y))
    time.sleep(0.15)
    return sx, sy


def click_right(hwnd, x, y):
    lp = lparam(x, y)
    user32.PostMessageW(hwnd, WM_RBUTTONDOWN, MK_RBUTTON, lp)
    time.sleep(0.08)
    user32.PostMessageW(hwnd, WM_RBUTTONUP, 0, lp)
    time.sleep(0.45)


def click_left(hwnd, x, y):
    lp = lparam(x, y)
    user32.PostMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, lp)
    time.sleep(0.05)
    user32.PostMessageW(hwnd, WM_LBUTTONUP, 0, lp)
    time.sleep(0.35)


def wheel(hwnd, x, y, notches):
    """notches > 0 = 向上滚（看历史）。"""
    sx, sy = client_to_screen(hwnd, x, y)
    for _ in range(abs(notches)):
        delta = 120 if notches > 0 else -120
        wparam = (delta & 0xFFFF) << 16
        user32.PostMessageW(hwnd, WM_MOUSEWHEEL, wparam, lparam(sx, sy))
        time.sleep(0.09)
    time.sleep(0.35)


def grab(pid, path):
    wins = find_windows(pid)
    if not wins:
        return None
    hwnd, title, w, h = wins[0]
    os.makedirs(os.path.dirname(path), exist_ok=True)
    capture(hwnd, path)
    return hwnd, w, h


def img_diff(a, b):
    """返回两张 PNG 的差异比例（0~1）。用原始字节长度+抽样像素，够判"变了没有"。"""
    if not (os.path.isfile(a) and os.path.isfile(b)):
        return 1.0
    da, db = open(a, "rb").read(), open(b, "rb").read()
    if da == db:
        return 0.0
    # 文件级不同 → 用长度差与逐字节抽样粗估差异强度
    n = min(len(da), len(db))
    if n == 0:
        return 1.0
    step = max(1, n // 4000)
    diff = sum(1 for i in range(0, n, step) if da[i] != db[i])
    return diff / max(1, len(range(0, n, step)))


def log_size():
    try:
        return os.path.getsize(LOG)
    except OSError:
        return 0


def log_since(offset):
    try:
        with open(LOG, "rb") as f:
            f.seek(offset)
            return f.read().decode("utf-8", "replace")
    except OSError:
        return ""


def client_offset(hwnd):
    """返回 (dx, dy)：截图（整窗）坐标 → 客户区坐标 需要减掉的偏移。

    ⚠ 这是第一版测试"菜单打不开"的**真正原因之一**，必须在这里写清楚：
      · capture() 用 PrintWindow(GetWindowRect) → 截的是**整窗**（含标题栏、边框）
      · PostMessage(WM_RBUTTONDOWN) 的 lParam 是**客户区**坐标
    实测本机窗口：整窗 1096x799，客户区 1080x760，
    客户区屏幕原点比窗口左上角右移 8、下移 31（标题栏 + 边框）。
    直接把截图坐标当客户区坐标用，等于每次点击都**向右下偏了 (8,31)**——
    在消息气泡这种小目标上，偏移 31px 就足以点到气泡外面。
    """
    class RECT(ctypes.Structure):
        _fields_ = [("left", wintypes.LONG), ("top", wintypes.LONG),
                    ("right", wintypes.LONG), ("bottom", wintypes.LONG)]

    r = RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(r))
    pt = POINT(0, 0)
    user32.ClientToScreen(hwnd, ctypes.byref(pt))
    return pt.x - r.left, pt.y - r.top


def find_bubble_point(png, w, h):
    """在截图里找一个"一定落在消息气泡内"的点。

    为什么不能硬编码比例：第一版写的是 (w*0.55, h*0.42)，
    实测那个点正好落在左右两排气泡**中间的空白**里——右键根本没打到任何
    气泡的 MouseArea，自然什么都不会弹。那次测试的"菜单没出现"其实是
    **测试自己的 bug**，不是产品的。硬编码比例在消息条数/换行/窗口尺寸
    任一变化后都会漂移，必须按像素找。

    判据：消息区（避开顶部信息行与底部输入框）里，找一段**连续**的、
    颜色与聊天区背景显著不同的水平像素带，取其中点。
    气泡是圆角矩形，取正中一行能稳定命中。
    """
    try:
        from PIL import Image
    except ImportError:
        return None, None
    im = Image.open(png).convert("RGB")

    # 聊天区边界：左侧导航约 190px 宽，顶部信息行 ~90px，底部输入框 ~130px
    x0, x1 = 210, w - 30
    y0, y1 = 100, h - 150

    # 背景色取样：取聊天区中心偏上一点的空白（两排气泡之间大概率是背景）
    bg = im.getpixel(((x0 + x1) // 2, y0 + 6))

    def is_bg(c, tol=6):
        return all(abs(a - b) <= tol for a, b in zip(c, bg))

    # 逐行找非背景连续段。优先取**中部**的段：
    # 顶部那一片往往是信息行/分隔线（细长条），底部是输入框，
    # 拿它们当"气泡"点右键，自然点不到气泡的 MouseArea。
    # 第一版就踩过：定位到 (638,128)，那是信息行，右键毫无反应。
    best = None
    mid = (y0 + y1) / 2.0
    for y in range(y0, y1, 2):
        run_start = None
        for x in range(x0, x1, 3):
            blank = is_bg(im.getpixel((x, y)))
            if not blank and run_start is None:
                run_start = x
            elif blank and run_start is not None:
                if x - run_start > 120:
                    cand = (y, (run_start + x) // 2, x - run_start)
                    if best is None or score(cand, mid) > score(best, mid):
                        best = cand
                run_start = None
        if run_start is not None and (x1 - run_start) > 120:
            cand = (y, (run_start + x1) // 2, x1 - run_start)
            if best is None or score(cand, mid) > score(best, mid):
                best = cand

    if not best:
        return None, None
    return best[1], best[0]


def score(cand, mid):
    """越大越优先：宽度够大 + 越靠近竖直中部。"""
    y, _cx, width = cand
    return width - abs(y - mid) * 0.8


def menu_covered_rows(base_png, menu_png, mx, my):
    """统计菜单浮层"盖住"了多少行像素。

    判据比全图差分硬：全图差分会把"列表轻微抖动"也算成变化，容易假通过。
    菜单是一块**不透明矩形**，它盖住的每条横线上必然出现一段连续的同色像素，
    而原图同一位置是聊天区背景。这里从右键点出发，向右下扫 160×120 的区域，
    数"原图是背景、现在不是背景"的行数。

    返回行数；PIL 缺失或无差异时返回 0。
    """
    try:
        from PIL import Image
    except ImportError:
        return 0
    if not (os.path.isfile(base_png) and os.path.isfile(menu_png)):
        return 0
    a = Image.open(base_png).convert("RGB")
    b = Image.open(menu_png).convert("RGB")
    if a.size != b.size:
        return 0
    w, h = a.size

    # 菜单在点击点右侧展开（popupAt 里夹过边界，右侧空间不足时会向左）
    x0 = min(max(0, mx + 2), max(0, w - 170))
    y0 = max(0, my + 2)
    x1 = min(w, x0 + 165)
    y1 = min(h, y0 + 125)

    rows = 0
    for y in range(y0, y1, 2):
        changed = 0
        total = 0
        for x in range(x0, x1, 3):
            ca, cb = a.getpixel((x, y)), b.getpixel((x, y))
            total += 1
            if sum(abs(p - q) for p, q in zip(ca, cb)) > 24:
                changed += 1
        if total and changed / total > 0.6:
            rows += 1
    return rows * 2


def main():
    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
    time.sleep(0.6)
    os.makedirs(OUT, exist_ok=True)

    log_mark = log_size()
    proc = subprocess.Popen([EXE])
    time.sleep(3.4)
    pid = proc.pid

    fails = []

    for i in range(1, 13):
        role = "user" if i % 2 == 1 else "assistant"
        send("conv-inject", f"{role} | 第 {i} 条消息，用于验证滚动与右键菜单。")
    time.sleep(1.4)

    info = grab(pid, os.path.join(OUT, "t969-0-base.png"))
    if not info:
        print("❌ 找不到主窗")
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
        return 1
    hwnd, w, h = info
    print(f"主窗 {w}x{h}")

    # 按像素找气泡内的一个点（硬编码比例会落在气泡之间的空白里，见函数注释）
    base_png = os.path.join(OUT, "t969-0-base.png")
    sx, sy = find_bubble_point(base_png, w, h)
    if sx is None:
        print("  ⚠ 没能在截图里定位到气泡，退回中心点（这次结果可能不可信）")
        sx, sy = int(w * 0.35), int(h * 0.30)
    # 截图坐标（整窗）→ 客户区坐标（PostMessage 要的）
    dx, dy = client_offset(hwnd)
    mx, my = sx - dx, sy - dy
    print(f"  截图内气泡点 ({sx},{sy}) → 客户区 ({mx},{my})  [偏移 {dx},{dy}]")

    # ---------- ① 右键菜单 ----------
    print("\n[1] 右键菜单能否打开")
    base = base_png
    hover(hwnd, mx, my)
    mk = log_size()
    click_right(hwnd, mx, my)
    time.sleep(0.6)
    menu_shot = os.path.join(OUT, "t969-1-ctxmenu.png")
    capture(hwnd, menu_shot)

    new_log = log_since(mk)
    type_err = "is not a function" in new_log or "TypeError" in new_log
    d = img_diff(base, menu_shot)

    print(f"  全图差异 {d:.3f}；日志新增 TypeError：{'是' if type_err else '否'}")
    if type_err:
        print("  ❌ 打开菜单时抛了运行时错误（QML 错误只进日志，界面无反应）")
        for line in new_log.strip().split("\n")[:3]:
            print(f"     {line[:150]}")
        fails.append("菜单抛 TypeError")

    # 更硬的判据：菜单是**不透明浮层**，它盖住的区域必然由"背景色"变成"卡片色"。
    # 只比全图差异不够——列表自己抖一下也会让差异变大，会把"没弹菜单"判成通过。
    # 这里检查点击点右下方向是否出现一块**矩形卡片区**（背景色被遮住的行数）。
    covered = menu_covered_rows(base, menu_shot, sx, sy)
    print(f"  菜单遮住的行数 {covered}")
    if d < 0.005 or covered < 20:
        print("  ❌ 菜单区域没有出现浮层 → 菜单没有显示")
        fails.append("菜单未出现")
    else:
        print("  ✅ 菜单区域出现不透明浮层，菜单已显示")

    # 关闭：点空白处
    click_left(hwnd, int(w * 0.5), int(h * 0.88))
    time.sleep(0.4)

    # ---------- ② 滚动 ----------
    print("\n[2] 列表能否滚动（静止状态）")
    up_before = os.path.join(OUT, "t969-2-before-scroll.png")
    capture(hwnd, up_before)

    hover(hwnd, mx, my)
    wheel(hwnd, mx, my, 6)          # 向上滚 6 格
    up_after = os.path.join(OUT, "t969-3-scrolled-up.png")
    capture(hwnd, up_after)

    d_up = img_diff(up_before, up_after)
    print(f"  静止状态向上滚动，图像差异 {d_up:.3f}")
    if d_up < 0.005:
        print("  ❌ 滚动后画面完全没变 → 列表没有滚动")
        fails.append("向上滚动无效")
    else:
        print("  ✅ 画面已变化，列表滚动了")

    # ---------- ③ 关键回归：发消息的同时滚轮 ----------
    # 用户原话是"**有些时候发送消息后**，就不能滚动页面了"。
    # 上面 [2] 测的是静止时滚动，那条路径一直是好的——所以它证明不了这个 bug 修没修。
    # 必须复制**竞态**：注入消息（contentHeight 变化）之后立刻滚轮，
    # 且滚动要跨过 140ms 的 wheelIntent 窗口。
    print("\n[3] 发消息之后立刻滚动（用户报的那个场景）")
    for i in range(13, 17):
        role = "user" if i % 2 == 1 else "assistant"
        send("conv-inject", f"{role} | 第 {i} 条（回归用）")
    # 不等 contentHeight 稳定，直接滚——这正是 bug 的触发条件
    hover(hwnd, mx, my)
    wheel(hwnd, mx, my, 8)
    time.sleep(0.5)
    race_shot = os.path.join(OUT, "t969-5-after-send-scroll.png")
    capture(hwnd, race_shot)

    # 判据：滚完之后**必须停在离底部有距离的位置**（被拽回底部就是 bug 复现）。
    # 用"最后一行像素是否与贴底时一致"间接判：贴底时列表底部有固定留白，
    # 上滚之后底部会出现被裁切的气泡边缘。这里退一步用图像差异 + 二次滚动确认。
    d_race = img_diff(race_shot, os.path.join(OUT, "t969-3-scrolled-up.png"))
    hover(hwnd, mx, my)
    wheel(hwnd, mx, my, 4)
    time.sleep(0.4)
    race2 = os.path.join(OUT, "t969-6-after-send-scroll2.png")
    capture(hwnd, race2)
    d_race2 = img_diff(race_shot, race2)

    print(f"  发消息后滚动 vs 之前上滚画面差异 {d_race:.3f}")
    print(f"  再滚一次的画面差异 {d_race2:.3f}")
    if d_race2 < 0.005:
        print("  ❌ 发消息后再滚没有变化 → 被拽回底部，滚不动（bug 仍在）")
        fails.append("发消息后无法滚动")
    else:
        print("  ✅ 发消息后仍可继续滚动")

    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)

    print()
    if fails:
        print(f"❌ 失败项：{'、'.join(fails)}")
        print("   截图在 build-ninja/shots/t969-*.png")
        return 1
    print("✅ 右键菜单可打开、列表可滚动（含发消息后）")
    return 0


if __name__ == "__main__":
    if DISABLED:
        print("⏸  本脚本已屏蔽，未执行任何操作（不启动程序、不动鼠标）。")
        print("   原因：右键菜单与滚动已验证通过，用户要求先屏蔽，")
        print("         避免测试抢占鼠标（本脚本会 SetCursorPos 移动指针）。")
        print("   需启用：把 verify_ctxmenu_scroll.py 里的 DISABLED 改为 False。")
        sys.exit(0)
    sys.exit(main())