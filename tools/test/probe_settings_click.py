"""设置页真实鼠标点击探针：启动 DeskMate→SetForegroundWindow→按导航项屏幕坐标
真实点击逐分类（含关于）→读 settings-ux-state 验证切换→重启验证回通用。
用于验证设置页导航点击链路（命令驱动绕过鼠标，此探针补真实点击）。"""
import os
import sys
import time
import ctypes
import subprocess

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import capture_shell as cs
from e2e_test import ipc

user32 = ctypes.windll.user32


class RECT(ctypes.Structure):
    _fields_ = [("left", ctypes.c_long), ("top", ctypes.c_long),
                ("right", ctypes.c_long), ("bottom", ctypes.c_long)]


class POINT(ctypes.Structure):
    _fields_ = [("x", ctypes.c_long), ("y", ctypes.c_long)]


def window_client_origin(hwnd):
    pt = POINT(0, 0)
    user32.ClientToScreen(hwnd, ctypes.byref(pt))
    return pt.x, pt.y


def click(x, y):
    user32.SetCursorPos(int(x), int(y))
    time.sleep(0.05)
    user32.mouse_event(0x0002, 0, 0, 0, 0)  # LEFTDOWN
    time.sleep(0.05)
    user32.mouse_event(0x0004, 0, 0, 0, 0)  # LEFTUP
    time.sleep(0.3)


def nav_item_rect(hwnd, key):
    # 通过 settings-ux-state 拿不到坐标；用 QML objectName 经命令通道读几何。
    r = ipc("settings-item-rect " + key)
    return r


def main():
    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
    time.sleep(0.5)
    proc = subprocess.Popen([cs.EXE, "--page", "settings"], cwd=cs.ROOT)
    time.sleep(2.5)
    wins = cs.find_windows(proc.pid)
    t = [x for x in wins if x[2] > 400 and x[3] > 300]
    if not t:
        print("no window")
        return 1
    hwnd = t[0][0]
    user32.SetForegroundWindow(hwnd)
    time.sleep(0.3)
    ox, oy = window_client_origin(hwnd)
    u = ipc("settings-ux-state").get("ux", {})
    print("open category:", u.get("category"), "(expect general)")
    # click about via real mouse using item rect command
    for key in ["about", "web", "general"]:
        r = ipc("settings-item-rect " + key)
        if not r.get("ok"):
            print("rect fail", key, r)
            continue
        g = r.get("rect", {})
        cx = ox + g.get("x", 0) + g.get("w", 0) / 2
        cy = oy + g.get("y", 0) + g.get("h", 0) / 2
        click(cx, cy)
        u = ipc("settings-ux-state").get("ux", {})
        print("click", key, "->", u.get("category"), "rows:", u.get("rowCount"))
    proc.terminate()
    time.sleep(0.5)
    # restart -> expect general
    proc = subprocess.Popen([cs.EXE, "--page", "settings"], cwd=cs.ROOT)
    time.sleep(2.5)
    u = ipc("settings-ux-state").get("ux", {})
    print("restart category:", u.get("category"), "(expect general)")
    proc.terminate()
    return 0


if __name__ == "__main__":
    sys.exit(main())