#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""E30 偶发失败的机制探针：剪贴板写入是否会被其它进程挤掉。

── 要验的假设 ──────────────────────────────────────────────────
E30 的判据是「写剪贴板 → 立刻读回来 → 必须等于刚写的内容」。
完整自测第一次跑时它 FAILED，紧接着单独跑、连跑两次都 PASS。
这种"时红时绿"不能靠重跑抹掉，必须先确定机制。

Windows 的剪贴板是**全局独占**资源：每次读写要先 `OpenClipboard()`，
成功后其它进程全部被挡，直到 `CloseClipboard()`。若此刻有别的进程
（剪贴板历史、输入法、杀软、用户刚复制过东西）正持着它，
`SetClipboardData` 会**失败**，而 Qt 的 `QClipboard::setText` 返回 void
——既不抛异常也不报错。于是"写进去了"是假的，读回来还是旧内容。

本探针量化两件事：
  ① 纯 Qt"写→读"循环的失败率（进程内，无其它干扰时的基线）
  ② 在外部进程高频抢占剪贴板时，同一循环的失败率

判据：若 ② 明显高于 ① 且非零，则 E30 的偶发 FAILED 是**剪贴板竞争**，
不是复制逻辑缺陷。此时正确修法是在复制接口加重试，而不是改测试阈值
（改阈值等于承认"用户点复制可能静默失败"是正常的）。

用法：
    python tools/test/probe_clipboard_race.py            # 两组对照，约 20 秒
    python tools/test/probe_clipboard_race.py --rounds 200
退出码：0 探针跑完（无论结论）；1 环境不具备（无 Windows 剪贴板）。
"""
import argparse
import ctypes
import ctypes.wintypes as wt
import sys
import time

user32 = ctypes.WinDLL("user32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)

CF_UNICODETEXT = 13
GMEM_MOVEABLE = 0x0002

# ⚠ 必须显式声明签名，否则 ctypes 默认按 C int（32 位）解释返回值，
# 64 位进程里 HWND/HANDLE/LPVOID 会被**截断成高 32 位丢失的值**。
# 本探针第一版就是漏了这几行，`GlobalLock` 返回的指针被截断，
# 于是 200/200 全报 "GlobalLock 失败"——看起来像"剪贴板完全不可用"，
# 实际是探针自己错了。这类错误最坏的地方是它**看起来像个结论**。
kernel32.GlobalAlloc.restype = wt.HGLOBAL
kernel32.GlobalAlloc.argtypes = [wt.UINT, ctypes.c_size_t]
kernel32.GlobalLock.restype = ctypes.c_void_p
kernel32.GlobalLock.argtypes = [wt.HGLOBAL]
kernel32.GlobalUnlock.restype = wt.BOOL
kernel32.GlobalUnlock.argtypes = [wt.HGLOBAL]

user32.OpenClipboard.restype = wt.BOOL
user32.OpenClipboard.argtypes = [wt.HWND]
user32.CloseClipboard.restype = wt.BOOL
user32.EmptyClipboard.restype = wt.BOOL
user32.GetClipboardData.restype = wt.HANDLE
user32.GetClipboardData.argtypes = [wt.UINT]
user32.SetClipboardData.restype = wt.HANDLE
user32.SetClipboardData.argtypes = [wt.UINT, wt.HANDLE]


def _open(retries=20, delay=0.002):
    """打开剪贴板，失败就短睡重试。返回 True=已拿到。"""
    for _ in range(retries):
        if user32.OpenClipboard(None):
            return True
        time.sleep(delay)
    return False


def read_clip_text():
    """用 Win32 读剪贴板文本（不经过 Qt，排除 Qt 封装的影响）。"""
    if not _open():
        return None, "OpenClipboard 失败"
    try:
        h = user32.GetClipboardData(CF_UNICODETEXT)
        if not h:
            return "", "空"
        ptr = kernel32.GlobalLock(h)
        if not ptr:
            return "", "GlobalLock 失败"
        try:
            text = ctypes.wstring_at(ptr)
        finally:
            kernel32.GlobalUnlock(h)
        return text, None
    finally:
        user32.CloseClipboard()


def write_clip_text(text):
    """用 Win32 写剪贴板文本。返回 (ok, reason)。"""
    if not _open():
        return False, "OpenClipboard 失败（被其它进程占着）"
    try:
        if not user32.EmptyClipboard():
            return False, "EmptyClipboard 失败"
        buf = ctypes.create_unicode_buffer(text)
        size = ctypes.sizeof(buf)
        h = kernel32.GlobalAlloc(GMEM_MOVEABLE, size)
        if not h:
            return False, "GlobalAlloc 失败"
        ptr = kernel32.GlobalLock(h)
        if not ptr:
            return False, "GlobalLock 失败"
        ctypes.memmove(ptr, buf, size)
        kernel32.GlobalUnlock(h)
        if not user32.SetClipboardData(CF_UNICODETEXT, h):
            return False, "SetClipboardData 失败"
        return True, None
    finally:
        user32.CloseClipboard()


def roundtrip_probe(rounds, label, holder=None):
    """连续做 N 次「写唯一串 → 立刻读回 → 比对」。返回失败计数与首条原因。"""
    fails = 0
    reasons = {}
    for i in range(rounds):
        if holder is not None:
            holder.step()
        token = f"__race_probe_{label}_{i}__"
        ok, why = write_clip_text(token)
        if not ok:
            fails += 1
            reasons[why] = reasons.get(why, 0) + 1
            continue
        got, why2 = read_clip_text()
        if why2 is not None and why2 != "空":
            fails += 1
            reasons[why2] = reasons.get(why2, 0) + 1
        elif got != token:
            fails += 1
            key = "读回内容不符（写入被静默丢弃）"
            reasons[key] = reasons.get(key, 0) + 1
    return fails, reasons


class Churner:
    """制造剪贴板竞争：不停开/关剪贴板，模拟其它程序争抢。"""

    def __init__(self):
        self.ops = 0

    def step(self):
        # 每 3 次抢一次，避免把探针自己饿死
        if self.ops % 3 == 0 and user32.OpenClipboard(None):
            user32.CloseClipboard()
        self.ops += 1


def main():
    ap = argparse.ArgumentParser(description="剪贴板竞争探针（验证 E30 偶发失败的机制）")
    ap.add_argument("--rounds", type=int, default=300, help="每组循环次数（默认 300）")
    args = ap.parse_args()

    if sys.platform != "win32":
        print("本探针只适用于 Windows（剪贴板是全局独占资源）")
        return 1

    saved, _ = read_clip_text()
    if saved is None:
        print("❌ 读不到剪贴板，环境不具备")
        return 1

    print(f"每组 {args.rounds} 次「写→立刻读回→比对」\n")

    t0 = time.time()
    f1, r1 = roundtrip_probe(args.rounds, "quiet")
    t1 = time.time()
    print(f"① 静默环境        ：失败 {f1}/{args.rounds}（{t1 - t0:.2f}s）")
    for k, v in r1.items():
        print(f"     · {k} × {v}")

    t0 = time.time()
    f2, r2 = roundtrip_probe(args.rounds, "race", Churner())
    t1 = time.time()
    print(f"② 有进程争抢剪贴板：失败 {f2}/{args.rounds}（{t1 - t0:.2f}s）")
    for k, v in r2.items():
        print(f"     · {k} × {v}")

    # 还原用户剪贴板
    if saved:
        write_clip_text(saved)

    print()
    if f2 > f1:
        print("结论：争抢环境下失败率更高 → E30 的偶发 FAILED 来自**剪贴板竞争**，")
        print("      不是复制逻辑缺陷。正确修法是在复制接口加重试（用户点复制同样会撞上）。")
    elif f2 == 0 and f1 == 0:
        print("结论：两种环境下都没失败。E30 的偶发失败可能来自别的路径")
        print("      （Qt 侧 setText 与 Win32 侧行为不同），需另设探针。")
    else:
        print(f"结论：失败率未随争抢上升（静默 {f1} / 争抢 {f2}），假设不成立，需复查。")
    return 0


if __name__ == "__main__":
    sys.exit(main())