#!/usr/bin/env python3
"""T-217：验证 SpiritPet 不会弹出控制台窗口。

背景
----
CMake 的 add_executable 默认使用 CONSOLE 子系统（PE Subsystem = 3），
Windows 会在进程启动时为它分配一个控制台窗口——用户双击图标就会看到一个黑窗，
既不需要也关不掉。修复方式是在 CMakeLists.txt 设 WIN32_EXECUTABLE TRUE（Subsystem = 2）。

判据（两条互相独立的证据）
--------------------------
A. 静态：PE 可选头偏移 0x5C 的 Subsystem 字段
     2 = IMAGE_SUBSYSTEM_WINDOWS_GUI → 系统不分配控制台
     3 = IMAGE_SUBSYSTEM_CONSOLE     → 系统分配控制台
   这是决定性判据：GUI 子系统进程在创建时就不会获得 Console。
B. 运行时：进程是否派生 conhost.exe 子进程
   CONSOLE 子系统进程由系统派生 conhost.exe 承载控制台；GUI 子系统没有。

负向验证（必做，否则 PASS 不可信）
----------------------------------
拿已知 CONSOLE 子系统的 cmd.exe 跑同样两条判据，必须判定为"有控制台"。
判定不出来 → 判据失效 → 整体 FAIL。

为什么不用这两个看似更直接的办法
--------------------------------
· 枚举窗口找 ConsoleWindowClass：控制台窗口属于 conhost.exe，不属于被测进程，
  按 PID 匹配永远找不到（本项目实测：负向验证时 cmd.exe 检出 0 个控制台窗口）。
· AttachConsole(pid)：在受限环境返回 ERROR_ACCESS_DENIED(5)，无法判定。

用法
----
    python tools/dev/check-no-console.py            # 负向 + 正向，全过退出码 0
    python tools/dev/check-no-console.py --exe X    # 指定被测 exe
"""
import argparse
import ctypes
import os
import struct
import subprocess
import sys
import time
from ctypes import wintypes

k = ctypes.windll.kernel32

SUBSYSTEM_GUI = 2
SUBSYSTEM_CONSOLE = 3


def pe_subsystem(path):
    """读取 PE 可选头 Subsystem 字段；解析失败返回 None。"""
    try:
        with open(path, "rb") as f:
            head = f.read(0x400)
        if len(head) < 0x200 or head[:2] != b"MZ":
            return None
        pe_off = struct.unpack_from("<I", head, 0x3C)[0]
        if head[pe_off:pe_off + 4] != b"PE\0\0":
            return None
        return struct.unpack_from("<H", head, pe_off + 0x5C)[0]
    except (OSError, struct.error):
        return None


class PROCESSENTRY32W(ctypes.Structure):
    _fields_ = [
        ("dwSize", wintypes.DWORD),
        ("cntUsage", wintypes.DWORD),
        ("th32ProcessID", wintypes.DWORD),
        ("th32DefaultHeapID", ctypes.POINTER(ctypes.c_ulong)),
        ("th32ModuleID", wintypes.DWORD),
        ("cntThreads", wintypes.DWORD),
        ("th32ParentProcessID", wintypes.DWORD),
        ("pcPriClassBase", ctypes.c_long),
        ("dwFlags", wintypes.DWORD),
        ("szExeFile", ctypes.c_wchar * 260),
    ]


def process_list():
    """返回 [(pid, ppid, exeName)]。"""
    TH32CS_SNAPPROCESS = 2
    INVALID = (0, 0xFFFFFFFF)
    snap = k.CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)
    out = []
    if snap in INVALID:
        return out
    try:
        e = PROCESSENTRY32W()
        e.dwSize = ctypes.sizeof(PROCESSENTRY32W)
        ok = k.Process32FirstW(snap, ctypes.byref(e))
        while ok:
            out.append((e.th32ProcessID, e.th32ParentProcessID, e.szExeFile))
            ok = k.Process32NextW(snap, ctypes.byref(e))
    finally:
        k.CloseHandle(snap)
    return out


def conhost_children(pid):
    """该进程是否派生了 conhost.exe 子进程。"""
    return [p[0] for p in process_list()
            if p[1] == pid and p[2].lower() == "conhost.exe"]


def kill_existing(exe_name):
    """清掉同名残留进程，避免干扰运行时判定。"""
    PROCESS_TERMINATE = 0x0001
    for pid, _ppid, name in process_list():
        if name.lower() == exe_name.lower():
            h = k.OpenProcess(PROCESS_TERMINATE, False, pid)
            if h:
                k.TerminateProcess(h, 1)
                k.CloseHandle(h)
    time.sleep(0.4)


def probe(exe, label, expect_console, settle=3.5):
    """返回 (是否符合预期, 是否判定为有控制台)。"""
    sub = pe_subsystem(exe)
    sub_txt = {
        SUBSYSTEM_GUI: "2 (WINDOWS_GUI)",
        SUBSYSTEM_CONSOLE: "3 (CONSOLE)",
    }.get(sub, "%s (未知/解析失败)" % sub)

    kill_existing(os.path.basename(exe))
    proc = subprocess.Popen([exe], cwd=os.path.dirname(exe) or ".")
    try:
        time.sleep(settle)
        alive = proc.poll() is None
        children = conhost_children(proc.pid)
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()

    has_console = (sub == SUBSYSTEM_CONSOLE) or bool(children)
    ok = (has_console == expect_console)

    print("[%s] %s" % (label, exe))
    print("   证据A  PE Subsystem = %s" % sub_txt)
    print("   证据B  进程存活 = %s | conhost.exe 子进程 = %s"
          % (alive, children if children else "无"))
    print("   综合判定：%s" % ("会弹控制台" if has_console else "不会弹控制台"))
    print("   结果：%s" % ("符合预期 PASS" if ok else "不符合预期 FAIL"))
    print()
    return ok, has_console


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default=None, help="被测 exe 路径")
    args = ap.parse_args()

    if args.exe:
        exe = os.path.abspath(args.exe)
        if not os.path.exists(exe):
            print("exe not found: %s" % exe)
            return 2
    else:
        root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
        exe = None
        for rel in ("build-ninja/bin/SpiritPet.exe", "build-debug/bin/SpiritPet.exe"):
            cand = os.path.join(root, rel)
            if os.path.exists(cand):
                exe = cand
                break
        if not exe:
            print("未找到 SpiritPet.exe，请先构建：tools/dev/build.ps1")
            return 2

    print("=" * 68)
    print("负向验证：cmd.exe（已知 CONSOLE 子系统）必须被判定为“有控制台”")
    print("=" * 68)
    neg_ok, _ = probe(os.path.join(os.environ["SystemRoot"], "System32", "cmd.exe"),
                      "负向-cmd.exe", expect_console=True, settle=1.5)

    print("=" * 68)
    print("正向验证：SpiritPet.exe 必须被判定为“不会弹控制台”")
    print("=" * 68)
    pos_ok, _ = probe(exe, "正向-SpiritPet", expect_console=False)

    print("=" * 68)
    if neg_ok and pos_ok:
        print("PASS：判据有效，且 SpiritPet 使用 GUI 子系统、不弹控制台")
        return 0
    if not neg_ok:
        print("FAIL：负向验证未通过——判据识别不出控制台，正向结论不可信")
        return 1
    print("FAIL：SpiritPet 仍会弹控制台（检查 CMakeLists 的 WIN32_EXECUTABLE）")
    return 1


if __name__ == "__main__":
    sys.exit(main())
