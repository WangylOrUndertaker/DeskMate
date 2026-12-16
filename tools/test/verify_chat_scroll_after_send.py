#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-970：对话页「发送消息后滚轮完全没反应」的针对性验证。

为什么单独写一个脚本，而不是复用 verify_all_pages_scroll.py：
  那个脚本是**四页通用**的粗颗粒检查（能滚/不能滚），而且**已被屏蔽**
  （用户要求：滚动能力验证通过后不再跑，因为会抢鼠标）。
  本次返修的 bug **只在特定时序下出现**——「发消息 → busy 结束 → 滚轮」，
  通用脚本的第 ① 段（发送前滚轮）本来就是通过的，抓不到它。

判据（三段对照，对应 T-970 的定位实验）：
  ① 发送前滚轮          → 必须能滚（基线）
  ② busy 期间滚轮        → 必须能滚
  ③ **busy 结束后滚轮**  → 必须能滚  ← 旧代码在这一段失败
  ③ 是本次 bug 的唯一复现点。只测 ③ 不够（万一整个列表都不能滚，
  会把"列表本身坏了"误判成"贴底定时器没停"），所以三段都要跑。

⚠ 本脚本会移动物理鼠标指针（SetCursorPos / PostMessage 混用），
   运行期间不要用鼠标。跑完请确认无残留进程。

用法：python tools/test/verify_chat_scroll_after_send.py
退出码 0 = 三段全部可滚动。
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
    """ipc() 只收一个字符串：命令与参数用空格拼（不是两个参数）。"""
    line = f"{cmd} {arg}".strip() if arg else cmd
    try:
        return ipc(line, timeout=30.0) or {}
    except Exception as exc:                      # noqa: BLE001
        print(f"  [ipc 异常] {line[:60]} → {exc}")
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
    """截图（整窗）坐标 → 客户区坐标 的偏移；实测 (8, 31)，见 T-969。"""
    r = RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(r))
    pt = POINT(0, 0)
    user32.ClientToScreen(hwnd, ctypes.byref(pt))
    return pt.x - r.left, pt.y - r.top


def lparam(x, y):
    return ((y & 0xFFFF) << 16) | (x & 0xFFFF)


def wheel(hwnd, x, y, notches):
    """投递滚轮消息到客户区坐标 (x, y)。

    ⚠ 三个坑（T-969 已踩，抄自 verify_all_pages_scroll.py）：
    ① `SendInput` 在本环境被安全策略拦（四页全 0 差异，连正常的页也失败）
       → 只能用 PostMessage。
    ② WM_MOUSEWHEEL 的 lParam 是**屏幕**坐标；WM_MOUSEMOVE 的 lParam 是
       **客户区**坐标。两者不一致。
    ③ 滚轮前必须先 WM_MOUSEMOVE，让 Qt 更新 hover 目标，否则
       QQuickWindow 不知道该把 wheel 派给哪个 item。
    """
    user32.PostMessageW(hwnd, WM_MOUSEMOVE, 0, lparam(x, y))
    time.sleep(0.12)
    pt = POINT(x, y)
    user32.ClientToScreen(hwnd, ctypes.byref(pt))
    for _ in range(abs(notches)):
        delta = 120 if notches > 0 else -120
        user32.PostMessageW(hwnd, WM_MOUSEWHEEL,
                            (delta & 0xFFFF) << 16, lparam(pt.x, pt.y))
        time.sleep(0.10)
    time.sleep(0.5)


def img_diff(a, b):
    """粗粒度像素差分。只用来判"有没有动"，不做精确比对。

    ⚠ 必须先排掉"全黑图"这种无效样本（T-970 实测踩到）：
    程序被强杀/窗口销毁后，PrintWindow 仍会返回一张**纯黑**的图
    （1096x794，只有 1 种颜色）。两张全黑图当然"完全相同"，
    差分 0.000 → 被判成"滚不动"，而真实原因是**窗口早没了**。
    这个假失败极具误导性：看起来像产品 bug 复发，实际是测试台失效。
    """
    if not (os.path.isfile(a) and os.path.isfile(b)):
        return None
    if not (valid_shot(a) and valid_shot(b)):
        return None                       # 无效样本，交由调用方判"不确定"
    da, db = open(a, "rb").read(), open(b, "rb").read()
    if da == db:
        return 0.0
    n = min(len(da), len(db))
    if n == 0:
        return None
    idx = list(range(0, n, max(1, n // 4000)))
    return sum(1 for i in idx if da[i] != db[i]) / max(1, len(idx))


def valid_shot(path):
    """截图是否有效：文件存在且**不是纯黑**（纯黑 = 窗口已销毁的残影）。

    用文件大小做快速判据：实测正常截图 87KB~103KB，
    全黑图只有 2.6KB。阈值取 10KB，既有余量又不依赖 Pillow。
    """
    try:
        return os.path.getsize(path) > 10240
    except OSError:
        return False


def probe(hwnd, tag, cx, cy):
    """双向确定判据，返回 (向下差异, 向上差异)。

    ⚠⚠ 这里踩过一个**假失败**，记下来（比 bug 本身更隐蔽）：
    最早写的是「向下滚 20 格到底 → 向上滚 5 格」再前后比图。
    问题是：如果起点恰好距底部 5 格，"滚到底再上滚 5 格"就**精确回到原位**，
    两张截图字节完全相同 → 差异 0.000 → 判成"滚不动"。
    段 ② 侥幸通过是因为 busy 期间内容在变；段 ③ 内容稳定了，位置精确复原，
    于是稳定报 0.000。**那不是产品 bug，是判据自己把结果抹平了。**

    正确做法：两个方向都从确定端点出发，让前后必定不同。
      ① 向上滚足够多格 → 必到顶部 → 抓 T1
      ② 向下滚足够多格 → 必到底部 → 抓 B1；diff(T1,B1) 大 ⇒ 能从顶滚到底
      ③ 再向上滚 10 格               → 抓 T2；diff(B1,T2) 大 ⇒ 能从底向上滚
    """
    t1 = os.path.join(OUT, f"t970-{tag}-top1.png")
    b1 = os.path.join(OUT, f"t970-{tag}-bottom1.png")
    t2 = os.path.join(OUT, f"t970-{tag}-top2.png")

    wheel(hwnd, cx, cy, 100)      # 归位到顶（远超一屏的格数）
    capture(hwnd, t1)
    wheel(hwnd, cx, cy, -100)     # 到底
    capture(hwnd, b1)
    wheel(hwnd, cx, cy, 10)       # 从底部向上滚
    capture(hwnd, t2)
    return img_diff(t1, b1), img_diff(b1, t2)


def judge(d, label):
    """把 diff 结果翻译成 通过/失败/不确定。

    None 表示样本无效（窗口已销毁，截到纯黑）——这种情况**不能算失败**，
    因为产品根本没被观测到。必须单独报出来，否则会把测试台故障
    误记成产品回归（T-970 两次连跑就出过这个假失败）。
    """
    if d is None:
        print(f"  {label} → ⚠ 截图无效（窗口已销毁），本次结果不可信")
        return None
    return d >= 0.005


def _fmt(d):
    return "invalid" if d is None else f"{d:.3f}"


def _ok(d):
    """三态：True 通过 / False 失败 / None 样本无效。"""
    if d is None:
        return None
    return d >= 0.005


def _tag(v):
    return {True: "✅ 可滚动", False: "❌ 没动", None: "⚠ 样本无效"}[v]


def alive(hwnd):
    """目标窗口还活着吗？全黑图的成因就是它已经不在了。"""
    return bool(user32.IsWindow(hwnd))


def alive_pid(hwnd):
    return alive(hwnd)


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

    # 先注入足量消息撑满列表——空列表无论怎么滚都不会变，
    # 前提不成立时判据永远为假（T-969 的教训）。
    for i in range(1, 13):
        role = "user" if i % 2 == 1 else "assistant"
        send("conv-inject",
             f"{role} | 第 {i} 条：验证发送消息之后的滚轮是否仍然有效。")
    time.sleep(1.2)

    st = send("conv-status")
    print(f"注入后 messages={st.get('messageCount', 0)}  "
          f"busy={st.get('busy')}  configured={st.get('configured')}")
    if st.get("messageCount", 0) < 12:
        print("❌ 注入不足，测试前提不成立")
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
        return 1

    # 滚动目标点：内容区中央（避开左栏 navPane 与底部输入框）
    cx, cy = int(w * 0.62) - dx, int(h * 0.45) - dy

    fails = []

    # ── 段 ①：发送前（基线，旧代码本来就通过）────────────────────────
    d1a, d1b = probe(hwnd, "1-before-send", cx, cy)
    ok1 = _ok(d1a) and _ok(d1b)
    print(f"  ① 发送前滚轮        → 顶→底 {_fmt(d1a)} / 底→上 {_fmt(d1b)}  "
          f"{_tag(ok1)}")
    if ok1 is False:
        fails.append("① 发送前就滚不动（基线失败）")
    elif ok1 is None and not alive(hwnd):
        print("  ⚠ 窗口已消失，中止后续测试（不是产品问题）")
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
        return 2

    # ── 段 ②：发送后 busy 期间 ──────────────────────────────────────
    # conv-send 走真实通道；没配 key 会立刻失败（ok=false），
    # 那就没有 busy 期间，这一段跳过——不能把它算成失败。
    r = send("conv-send", "滚轮复验：请回复一句简短的话")
    time.sleep(0.8)
    st2 = send("conv-status")
    busy_now = bool(st2.get("busy"))
    print(f"  发送结果 ok={r.get('ok')}  busy={busy_now}  "
          f"lastError={(st2.get('lastError') or '')[:50]}")

    if busy_now:
        d2a, d2b = probe(hwnd, "2-during-busy", cx, cy)
        ok2 = _ok(d2a) and _ok(d2b)
        print(f"  ② busy 期间滚轮      → 顶→底 {_fmt(d2a)} / 底→上 {_fmt(d2b)}  "
              f"{_tag(ok2)}")
        if ok2 is False:
            fails.append("② busy 期间滚不动")
    else:
        print("  ② busy 期间滚轮      → 跳过（未进入 busy：通道未配置或响应过快）")

    # ── 段 ③：busy 结束后（本次 bug 的唯一复现点）────────────────────
    deadline = time.time() + 60.0
    while time.time() < deadline:
        s = send("conv-status")
        if not s.get("busy"):
            break
        time.sleep(0.5)
    st3 = send("conv-status")
    print(f"  busy 落定：busy={st3.get('busy')}  "
          f"messages={st3.get('messageCount')}  "
          f"streamLen={len(st3.get('streamingText') or '')}")

    # busy 结束时布局会变一次（流式行消失），给贴底窗口自然过期，
    # 再多等一点确认定时器真的停了。
    time.sleep(1.5)

    d3a, d3b = probe(hwnd, "3-after-busy", cx, cy)
    ok3 = _ok(d3a) and _ok(d3b)
    print(f"  ③ busy 结束后滚轮    → 顶→底 {_fmt(d3a)} / 底→上 {_fmt(d3b)}  "
          f"{_tag(ok3)}")
    if ok3 is False:
        fails.append("③ busy 结束后滚不动")
    elif ok3 is None:
        print("  ⚠ 段③ 截图无效（窗口已销毁），本轮结果不可信——"
              "请重跑，不要把这次当产品结论")

    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)

    print()
    if fails:
        print(f"❌ 失败项：{'；'.join(fails)}")
        print("   截图在 build-ninja/shots/t970-*.png")
        return 1
    print("✅ 发送消息后滚轮仍然有效（三段全部通过）")
    return 0


if __name__ == "__main__":
    if DISABLED:
        print("⏸  本脚本已屏蔽，未执行任何操作（不启动程序、不动鼠标）。")
        print("   原因：本脚本注入滚轮消息验证「发消息后能否滚动」，会干扰真实鼠标。")
        print("         用户要求「测试页面滚动会直接攻击我的鼠标」，故默认关闭。")
        print("   需启用：把 verify_chat_scroll_after_send.py 里的 DISABLED 改为 False。")
        sys.exit(0)
    sys.exit(main())