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


def kill_leftovers():
    """清掉残留的 SpiritPet 实例，返回被清掉的数量。

    为什么必须做（T-232 门禁实测踩到）：灵宠是**单实例**程序。若本脚本启动前
    已有一个实例在跑（例如上一项检查/上一次自测尚未退干净），新进程会在启动时
    发现管道被占而**立即自行退出**，于是 selftest 根本没开始跑 → state.json 永远
    不变 → 本脚本报"用户设置未被测试改动（无法验证还原机制）"。
    这个报错把"环境里有残留进程"伪装成"产品还原机制坏了"，是误诊。
    前置清理后，本脚本测的就只剩它自己要测的东西。
    """
    n = 0
    try:
        out = subprocess.run(["tasklist", "/FI", "IMAGENAME eq SpiritPet.exe"],
                             capture_output=True, text=True, errors="replace")
        if "SpiritPet.exe" in (out.stdout or ""):
            subprocess.run(["taskkill", "/F", "/IM", "SpiritPet.exe"],
                           capture_output=True)
            n = (out.stdout or "").count("SpiritPet.exe")
            time.sleep(1.0)   # 等文件句柄/管道释放
    except Exception:
        pass
    return n


def main():
    root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    exe = find_exe(root)
    if not exe:
        print("未找到 SpiritPet.exe，请先构建")
        return 2
    if not os.path.exists(STATE):
        print("未找到 %s，跳过（无用户设置可测）" % STATE)
        return 0

    killed = kill_leftovers()
    if killed:
        print("  已清理 %d 个残留 SpiritPet 实例（否则新进程会被单实例机制挤掉）" % killed)

    with open(STATE, "rb") as f:
        original_bytes = f.read()
    original = snap()
    print("用户原始设置 =", original)

    ok1 = ok2 = False
    try:
        # ---- ① 强杀 ----
        #
        # 固定 sleep(6.0) 曾是本脚本的脆弱点（T-232 实测踩到）：机器负载高时
        # （例如门禁里前面刚跑完单实例/无控制台检查），6 秒内 selftest 还没走到
        # E11 改皮肤那一步，state.json 尚未变化 → changed=False → 误报
        # "用户设置未被测试改动（无法验证还原机制）"，把一个时序问题伪装成产品缺陷。
        # 改为**轮询直到设置真的被改动**再强杀，最长等 30s；这样既不会误报，
        # 也不会因为"恰好等得久"而放松断言（没变化仍然 FAIL）。
        p = subprocess.Popen([exe, "--selftest"], cwd=os.path.dirname(exe))
        deadline = time.time() + 30.0
        mid = snap()
        while time.time() < deadline:
            time.sleep(0.5)
            mid = snap()
            if mid != original:
                break
        waited = 30.0 - max(0.0, deadline - time.time())
        if mid == original:
            # 关键：把"进程是不是还活着"作为证据打出来。
            # 进程已死 = 被单实例机制挤掉 / 启动即崩，属于**环境或启动问题**；
            # 进程活着但设置没变 = selftest 没走到改设置那一步，才是**测试覆盖问题**。
            # 两者都不是"还原机制坏了"，不区分就只能瞎猜（T-232 就踩过这个坑）。
            still = p.poll() is None
            print("  ⚠ 等了 %.1fs，自测仍未改动用户设置" % 30.0)
            if still:
                print("     进程仍存活 → selftest 没跑到改设置那一步（测试覆盖问题，"
                      "不是还原机制坏了）")
            else:
                print("     进程已退出（exit=%s）→ 自测根本没跑起来。"
                      "最常见原因：已有一个 SpiritPet 实例占着单实例管道，"
                      "新进程启动即退（环境问题，不是产品缺陷）" % p.poll())
        p.kill()
        p.wait(timeout=10)
        time.sleep(1.0)

        dead = snap()
        has_backup = os.path.exists(BACKUP)
        changed = dead != original
        print("  运行中(%.1fs) = %s" % (waited, mid))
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
