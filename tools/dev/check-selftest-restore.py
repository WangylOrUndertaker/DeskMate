#!/usr/bin/env python3
"""T-219：验证「selftest 被强杀后，用户设置仍会在下次启动时自动还原」。

背景（真实发生的缺陷）
----------------------
selftest 会改用户的皮肤/尺寸来做断言，原设计是"启动时备份、退出前还原"。
但还原只挂在正常退出路径上——进程一旦被强杀（Stop-Process / 沙箱超时 / 用户关窗口 / 崩溃），
还原永不执行，用户数据就被永久留在测试值上。本项目实测发生过：
一次用于 UI 截图核验的脚本用 proc.terminate() 强杀程序，把用户皮肤留在了 pink。

修法
----
启动时把备份落盘到 `pet3d-state.json.selftest-backup`；下次启动若发现该文件残留，
说明上次没走完还原，先用它覆盖回去再继续。这样无论被强杀多少次，
用户数据最多被污染到"下一次启动前"。

本脚本验什么
------------
① 强杀 selftest 后，state.json 确实残留测试值，且**兜底备份文件存在**；
② 再次正常运行 selftest，用户设置必须**完全还原**（含 updatedAt 时间戳），且备份文件被清理。

注意：本脚本会临时改动并还原用户的 state.json。它先记录原始内容，结束时强制写回，
即使中途异常也不会把测试值留在用户文件里。
"""
import json
import os
import subprocess
import sys
import time

STATE = os.path.expanduser(r"~\.workbuddy\pet3d-state.json")
BACKUP = STATE + ".selftest-backup"


def find_exe(root):
    for rel in ("build-ninja/bin/SpiritPet.exe", "build-debug/bin/SpiritPet.exe"):
        p = os.path.join(root, rel)
        if os.path.exists(p):
            return p
    return None


def snap():
    with open(STATE, encoding="utf-8") as f:
        d = json.load(f)
    return d.get("skin"), d.get("petSize"), d.get("updatedAt")


def main():
    root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    exe = find_exe(root)
    if not exe:
        print("未找到 SpiritPet.exe，请先构建")
        return 2
    if not os.path.exists(STATE):
        print("未找到 %s，跳过（无用户设置可测）" % STATE)
        return 0

    with open(STATE, "rb") as f:
        original_bytes = f.read()
    original = snap()
    print("用户原始设置 =", original)

    ok1 = ok2 = False
    try:
        # ---- ① 强杀 ----
        p = subprocess.Popen([exe, "--selftest"], cwd=os.path.dirname(exe))
        time.sleep(6.0)
        mid = snap()
        p.kill()
        p.wait(timeout=10)
        time.sleep(1.0)

        dead = snap()
        has_backup = os.path.exists(BACKUP)
        changed = dead != original
        print("  运行中(6s)   =", mid)
        print("  强杀后       =", dead)
        print("  兜底备份存在 =", has_backup)
        ok1 = changed and has_backup

        # ---- ② 再次正常运行，必须自动还原 ----
        p2 = subprocess.Popen([exe, "--selftest"], cwd=os.path.dirname(exe))
        try:
            p2.wait(timeout=90)
        except subprocess.TimeoutExpired:
            p2.kill()
        time.sleep(1.5)

        final = snap()
        backup_gone = not os.path.exists(BACKUP)
        print("  再次正常运行 =", final)
        print("  备份已清理   =", backup_gone)
        ok2 = (final == original) and backup_gone
    finally:
        # 无论测试结果如何，强制把用户原始内容写回（铁律：不得留下测试污染）
        with open(STATE, "wb") as f:
            f.write(original_bytes)
        if os.path.exists(BACKUP):
            os.remove(BACKUP)
        print("已把用户设置写回原始内容")

    print()
    if ok1 and ok2:
        print("PASS：强杀后留兜底备份，下次启动自动还原到原始设置（含时间戳）")
        return 0
    if not ok1:
        print("FAIL：强杀后没有留下兜底备份，或用户设置未被测试改动（无法验证还原机制）")
    if not ok2:
        print("FAIL：再次运行后用户设置未还原，或兜底备份未清理")
    return 1


if __name__ == "__main__":
    sys.exit(main())
