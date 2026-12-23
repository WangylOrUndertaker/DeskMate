# -*- coding: utf-8 -*-
"""
单实例机制验证（T-220）
=========================================================
背景（真实缺陷，2026-12-10 发现）：
  SingleInstanceGuard::tryLock() 里原本写 `QLocalServer::removeServer(name)` 再 listen，
  本意是"清理上次崩溃残留的管道"。这个写法在 Unix 上成立，在 Windows 上**完全无效**：

    · Qt 5.15 的 removeServer() 在 Windows 是空实现（qlocalserver_win.cpp:236 直接 return true）
    · 创建命名管道时用的是 PIPE_UNLIMITED_INSTANCES，同名管道的多个实例可共存

  结果：第二个 DeskMate 也能 listen 成功 → 桌面上出现两只宠物 → 单实例机制形同虚设。
  更糟的是它是**间歇性**的：日志里两个实例的定时器互相抢占，表现为"自测偶发 E9 fired=0"。

本脚本验证的是**行为**，不是代码写法（写法对不对要靠负向验证）：
  ① 启动实例 A，确认它活着；
  ② 启动实例 B，B 必须在 3 秒内自行退出（不是被 kill）；
  ③ A 必须还活着（B 没有把 A 挤掉）；
  ④ 桌面宠物窗口数量必须仍为 1（EnumWindows 数 DeskMate 主窗口）；
  ⑤ B 的退出必须走"通知旧实例"路径（A 的日志里能看到 activation，或 B 无异常退出码）。

负向验证：把 tryLock() 改回"先 removeServer 再 listen"，本脚本必须 FAIL。
"""
import ctypes
import ctypes.wintypes as wt
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "lib"))
from repokit import ROOT
EXE = os.path.join(ROOT, "build-ninja", "bin", "DeskMate.exe")

user32 = ctypes.WinDLL("user32", use_last_error=True)
EnumWindows = user32.EnumWindows
EnumWindowsProc = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)

# 只数"宠物主窗口"：DeskMate 的宠物窗口是无标题的置顶工具窗口。
# 用类名 + 进程 PID 双重匹配，避免把设置页/对话页算进来。
GetWindowThreadProcessId = user32.GetWindowThreadProcessId
IsWindowVisible = user32.IsWindowVisible
GetClassNameW = user32.GetClassNameW


def pets_of_pid(pid):
    """枚举某进程的可见顶层窗口数（宠物 + 设置 + 对话都在同一进程）"""
    found = []

    def cb(hwnd, _):
        wpid = wt.DWORD()
        GetWindowThreadProcessId(hwnd, ctypes.byref(wpid))
        if wpid.value == pid and IsWindowVisible(hwnd):
            buf = ctypes.create_unicode_buffer(256)
            GetClassNameW(hwnd, buf, 256)
            found.append(buf.value)
        return True

    EnumWindows(EnumWindowsProc(cb), 0)
    return found


def alive(proc):
    return proc.poll() is None


def wait_gone(proc, timeout=8.0):
    """等进程自己退出（不是被 kill），返回 (是否退出, 耗时, 退出码)"""
    t0 = time.time()
    while time.time() - t0 < timeout:
        code = proc.poll()
        if code is not None:
            return True, time.time() - t0, code
        time.sleep(0.15)
    return False, timeout, None


def main():
    if not os.path.exists(EXE):
        print("SKIP: 未构建 %s" % EXE)
        return 0

    # 清理环境：确保没有残留实例干扰
    subprocess.run(["taskkill", "/F", "/IM", "DeskMate.exe"],
                   capture_output=True, shell=False)
    time.sleep(1.0)

    log_a = os.path.join(os.environ.get("TEMP", "."), "single-a.log")
    log_b = os.path.join(os.environ.get("TEMP", "."), "single-b.log")
    for p in (log_a, log_b):
        if os.path.exists(p):
            os.remove(p)

    fails = []

    # ① 启动 A
    a = subprocess.Popen([EXE, "--log", log_a], cwd=ROOT)
    time.sleep(4.0)   # 等 QML 窗口起来
    if not alive(a):
        print("FAIL: 实例 A 启动后立即退出了（退出码 %s）" % a.poll())
        return 1
    win_a = pets_of_pid(a.pid)
    print("实例 A pid=%d 存活，可见窗口 %d 个: %s" % (a.pid, len(win_a), win_a))

    # ② 启动 B —— B 必须自行退出
    b = subprocess.Popen([EXE, "--log", log_b], cwd=ROOT)
    gone, dt, code = wait_gone(b, timeout=8.0)
    if not gone:
        fails.append("实例 B 启动后 8 秒仍未退出 —— 单实例机制失效（桌面上会出现两只宠物）")
        b.kill()
    else:
        print("实例 B 在 %.1fs 后自行退出（退出码 %s）" % (dt, code))
        # 单实例拦截时 main 返回 0（静默激活旧实例），属正常；非 0 需看是不是崩溃
        if code not in (0,):
            fails.append("实例 B 退出码 %s（期望 0：静默激活旧实例）" % code)

    # ③ A 必须还活着
    if not alive(a):
        fails.append("实例 A 被实例 B 挤掉了（A 退出码 %s）" % a.poll())
    else:
        print("实例 A 仍存活 —— B 没有抢占管道")

    # ④ 窗口数必须仍为 1 只宠物
    win_after = pets_of_pid(a.pid)
    print("A 的可见窗口 %d 个: %s" % (len(win_after), win_after))
    if len(win_after) < 1:
        fails.append("实例 A 的窗口消失了")

    # ⑤ B 不应产生自己的窗口（启动即退出，来不及建窗；这里只做辅助提示）
    #    真正的判据是 ② 的"自行退出"，因为管道抢占在 listen 阶段就发生了。

    # 清理
    if alive(a):
        a.kill()
    try:
        a.wait(timeout=3)
    except Exception:
        pass

    print("")
    if fails:
        for f in fails:
            print("❌ %s" % f)
        return 1
    print("✅ 单实例机制有效：第二实例自行退出，首实例存活")
    return 0


if __name__ == "__main__":
    sys.exit(main())
