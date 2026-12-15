#!/usr/bin/env python3
"""T-282 视觉核对：右键菜单独立成窗后，是否**完整显示**且**不遮挡宠物**。

为什么必须有这个脚本：用户附截图指出两件事——"菜单没办法一个页面展示完全"
（只剩 2 项）和"把宠物遮挡了"。这两条都**不能**靠读窗口几何间接证明：

  · 窗口高度 160px 不代表 5 项都画出来了——Popup 时代窗口尺寸也是"看起来正常"，
    真正的问题是内容被父窗口裁掉；
  · overlapsPet=false 只说明矩形不相交，不说明"看起来舒服"。

所以要看真图。脚本走真实链路：
  启动 → 经命令通道 open-menu（等价于右键宠物）→ 抓宠物窗与菜单窗
  → 按屏幕坐标拼成一张 → 打印实测的项数/重叠/在屏内。

用法：python tools/test/capture_menu.py
产物：docs/design/screenshots/T-282-menu-beside-pet.png
"""
import os
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "test"))
from capture_manual import grab_by_hwnd        # noqa: E402
from capture_bubble import read_png, write_png  # noqa: E402
from capture_ui import EXE, stop_app            # noqa: E402
from e2e_test import ipc                        # noqa: E402

OUT_DIR = os.path.join(ROOT, "docs", "design", "screenshots")
PAD = 8


def find_window(title):
    """按标题找顶层窗口，返回 {hwnd, x, y, w, h} 或 None。"""
    import ctypes
    from ctypes import wintypes

    user32 = ctypes.WinDLL("user32", use_last_error=True)
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def cb(hwnd, _):
        if not user32.IsWindowVisible(hwnd):
            return True
        n = user32.GetWindowTextLengthW(hwnd)
        if n <= 0:
            return True
        buf = ctypes.create_unicode_buffer(n + 1)
        user32.GetWindowTextW(hwnd, buf, n + 1)
        if buf.value == title:
            r = wintypes.RECT()
            user32.GetWindowRect(hwnd, ctypes.byref(r))
            found.append({
                "hwnd": hwnd, "x": r.left, "y": r.top,
                "w": r.right - r.left, "h": r.bottom - r.top,
            })
        return True

    user32.EnumWindows(cb, 0)
    return found[0] if found else None


def main():
    stop_app()
    time.sleep(0.5)
    proc = subprocess.Popen([EXE], cwd=ROOT)
    time.sleep(3.0)

    reply = ipc("open-menu")
    print("open-menu reply:", {k: v for k, v in reply.items() if k != "menu"})
    menu = reply.get("menu") or {}
    print("menu geometry:", menu)

    # 断言口径直接打出来，免得看图的人还要自己算
    ok_items = menu.get("itemCount") == 4          # 4 个可点项（分隔线不算）
    ok_no_overlap = menu.get("overlapsPet") is False
    ok_inside = menu.get("insideScreen") is True
    print("项数=4 :", ok_items, "| 不遮挡宠物 :", ok_no_overlap,
          "| 完整在屏内 :", ok_inside)

    # 宠物窗没有 setTitle（它无边框且不进任务栏，标题对用户不可见），
    # 因此不能按标题找。改为从 status 命令拿 hwnd，再按 hwnd 取屏幕矩形。
    # 菜单窗有标题，但同样优先用 open-menu 回传的几何，少一次枚举。
    st = ipc("status").get("status", {})
    pet_geo = st.get("window", {}).get("geometry", {})
    pet_hwnd = st.get("window", {}).get("hwnd")
    pet = None
    if pet_geo and pet_hwnd:
        pet = {"hwnd": pet_hwnd,
               "x": pet_geo["x"], "y": pet_geo["y"],
               "w": pet_geo["width"], "h": pet_geo["height"]}
    menu_win = find_window("DeskMate菜单")
    print("pet win:", pet)
    print("menu win:", menu_win)

    if pet and menu_win:
        pet_png = os.path.join(OUT_DIR, "_tmp_pet.png")
        menu_png = os.path.join(OUT_DIR, "_tmp_menu.png")
        grab_by_hwnd(pet["hwnd"], pet_png)
        grab_by_hwnd(menu_win["hwnd"], menu_png)

        # 两窗屏幕坐标并集 → 同一张图，才能看出"离多远、有没有压住"
        left = min(pet["x"], menu_win["x"]) - PAD
        top = min(pet["y"], menu_win["y"]) - PAD
        right = max(pet["x"] + pet["w"], menu_win["x"] + menu_win["w"]) + PAD
        bottom = max(pet["y"] + pet["h"], menu_win["y"] + menu_win["h"]) + PAD
        W, H = right - left, bottom - top

        # read_png 返回 (w, h, rows)，其中 rows[y] 是扁平字节串（每像素 3 字节），
        # 不是二维列表——第一版按 rows[y][x] 写成三元组解包，直接 TypeError。
        canvas = [bytearray(b"\x00" * (W * 3)) for _ in range(H)]

        def blit(png_path, ox, oy):
            w, h, rows = read_png(png_path)
            for y in range(h):
                ty = oy + y
                if not (0 <= ty < H):
                    continue
                src = rows[y]
                dst = canvas[ty]
                for x in range(w):
                    tx = ox + x
                    if not (0 <= tx < W):
                        continue
                    r, g, b = src[x * 3:x * 3 + 3]
                    # PrintWindow 对透明窗口给的背景是纯黑。取最大值判"是不是黑"，
                    # 避免深色像素（宠物眼睛、菜单文字）被误当透明挖掉。
                    if max(r, g, b) < 8:
                        continue
                    dst[tx * 3:tx * 3 + 3] = bytes((r, g, b))

        blit(pet_png, pet["x"] - left, pet["y"] - top)
        blit(menu_png, menu_win["x"] - left, menu_win["y"] - top)

        out = os.path.join(OUT_DIR, "T-282-menu-beside-pet.png")
        write_png(out, W, H, canvas)
        print("✅", out, f"({W}x{H})")
        os.remove(pet_png)
        os.remove(menu_png)
    else:
        print("❌ 找不到窗口，无法拼图")

    stop_app()
    return 0 if (ok_items and ok_no_overlap and ok_inside) else 1


if __name__ == "__main__":
    sys.exit(main())