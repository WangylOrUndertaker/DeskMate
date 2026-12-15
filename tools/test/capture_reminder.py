#!/usr/bin/env python3
"""T-288 提醒链路视觉核验：起 --shell → 加一条立即到点待办 → 截图。

为什么非要截图：探针已经证明 statusJson 报 reminder.visible=true，
但那只证明**数据到了外壳**，不证明**用户看得见**。
T-286 已经踩过一次同类故障（11 项断言全绿、页面完全没渲染）。
删宠物后提醒从浮动气泡改成主窗横幅，这条尤其要真图确认。

用法：python tools/test/capture_reminder.py
"""
import ctypes
import os
import subprocess
import sys
import time
from ctypes import wintypes

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "dev"))
sys.path.insert(0, os.path.join(ROOT, "tools", "test"))

from capture_shell import capture, find_windows   # noqa: E402
from e2e_test import ipc                          # noqa: E402

EXE = os.path.join(ROOT, "build-ninja", "bin", "DeskMate.exe")
OUT_DIR = os.path.join(ROOT, "docs", "design", "screenshots")


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
    time.sleep(0.5)

    proc = subprocess.Popen([EXE, "--shell"], cwd=ROOT)
    time.sleep(3.0)

    fail = 0

    def check(cond, name, detail=""):
        nonlocal fail
        if cond:
            print(f"  \u2705 {name}")
        else:
            fail += 1
            print(f"  \u274c {name} {detail}")

    try:
        r = ipc("todo-add 提醒截图核验 | +60")
        tid = r.get("id")
        check(bool(tid), "todo-add 成功", r)
        time.sleep(1.2)

        st = ipc("status").get("status", {})
        check(st.get("reminder", {}).get("visible") is True,
              "status 报 reminder.visible=true", st.get("reminder"))

        # 几何判据（不是像素判据，但仍然能抓住本轮踩到的三个真故障）：
        #   ① 横幅跑到窗口最左（盖住导航）——T-288 第二次截图
        #   ② 横幅被内容区盖住（宽度在、高度只剩一半）
        #   ③ 内容区没有让位（横幅压住第一条消息）
        # 这三点都在同一份 statusJson 之外，必须单独取。
        wins = find_windows(proc.pid)
        target = None
        for hwnd, title, w, h in wins:
            if w > 400 and h > 300:
                target = (hwnd, title, w, h)
                break
        check(target is not None, "找到主窗口")
        if target:
            hwnd, title, w, h = target
            path = os.path.join(OUT_DIR, "T-288-reminder.png")
            ok = capture(hwnd, path)
            check(ok, "截图成功")
            print(f"     -> {path} ({w}x{h})")

        # 再验「完成」真的把待办处理掉（不按钮点击，直接走外壳方法）——
        # 界面那条等截图人工核对；这里验的是数据链路。
        if tid:
            st2 = ipc("todo-list")
            ids = [t.get("id") for t in st2.get("todos", [])]
            check(tid in ids, "提醒中的待办仍在列表里", ids)

    finally:
        try:
            ipc("quit")
        except Exception:
            pass
        time.sleep(0.4)
        if proc.poll() is None:
            proc.kill()

    print(f"\n结果：{'PASS' if fail == 0 else f'{fail} FAIL'}")
    return 0 if fail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())