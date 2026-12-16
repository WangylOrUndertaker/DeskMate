#!/usr/bin/env python3
"""T-967 聊天列表交互验证：注入多条消息 → 同一进程内截图。

为什么必须这样验：E28~E31 只覆盖 C++ 侧判据（剪贴板 / 复制 / 清空），
**证明不了 QML 的滚动行为与浮层按钮长什么样**——那是本次四个问题里的三个。
而且不能复用 capture_shell.py 的 main()：它会先 taskkill 再重启，
注入的消息全丢，截出来还是空列表。所以这里复用它的 find_windows/capture，
自己管进程生命周期。

用法：python tools/test/verify_chat_scroll.py
退出码 0 = 通过。
"""
import json
import os
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "test"))
EXE = os.path.join(ROOT, "build-ninja", "bin", "DeskMate.exe")
OUT_DIR = os.path.join(ROOT, "build-ninja", "shots")

from e2e_test import ipc                      # noqa: E402
from capture_shell import find_windows, capture   # noqa: E402


def send(cmd, arg=""):
    # ipc() 只收一个字符串：命令与参数用空格拼接（不是两个参数）
    line = f"{cmd} {arg}".strip() if arg else cmd
    try:
        # ipc() 已经返回解析好的 dict，不要再 json.loads 一次
        return ipc(line, timeout=8.0) or {}
    except Exception as exc:      # noqa: BLE001
        print(f"  [ipc 异常] {line[:60]} → {exc}")
        return {"_error": str(exc)}


def grab(pid, path):
    """找主窗并截图，返回是否成功。"""
    wins = find_windows(pid)
    if not wins:
        return False
    hwnd, title, w, h = wins[0]
    os.makedirs(os.path.dirname(path), exist_ok=True)
    capture(hwnd, path)
    print(f"截图：{path}（{w}x{h}）")
    return True


def main():
    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
    time.sleep(0.6)
    os.makedirs(OUT_DIR, exist_ok=True)

    proc = subprocess.Popen([EXE])
    time.sleep(3.2)
    pid = proc.pid

    fail = 0

    # 注入 15 条撑满列表（奇数 user / 偶数 assistant，模拟真实对话）
    for i in range(1, 16):
        role = "user" if i % 2 == 1 else "assistant"
        send("conv-inject",
             f"{role} | 第 {i} 条测试消息：验证列表滚动位置、贴底跟随与一键置底按钮。")

    time.sleep(1.5)

    st = send("conv-status")
    cnt = st.get("messageCount", 0)
    print(f"注入后消息数：{cnt}")
    if cnt < 15:
        print(f"❌ 注入失败：messages={cnt}")
        fail += 1

    if not grab(pid, os.path.join(OUT_DIR, "t967-injected.png")):
        print("❌ 找不到主窗，无法截图")
        fail += 1

    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)

    print("\n结果：", "通过" if fail == 0 else f"{fail} 项失败")
    return 0 if fail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())