#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""崩溃取证探针（T-948 / D-80，架构 P2-3「崩溃可取证」判据）。

人为触发一次崩溃（DeskMate.exe --crash-probe），验证：
  ① 进程异常退出（非 0）；
  ② ~/.workbuddy/crash/ 出现本次的 .dmp（minidump）；
  ③ dump 旁有 .txt 指向会话日志（排障两份材料一起拿）。

用法：
    python tools/test/crash_probe.py
退出码：0 = 取证产物齐全；1 = 缺产物（崩溃取证未生效）。

注意：本脚本会真的让一个 DeskMate 实例崩溃——那是它的职责。
跑之前确保没有正在使用的 DeskMate（单实例会让探针实例秒退、不触发崩溃）。
"""
import io
import os
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def main():
    exe = os.path.join(ROOT, "build-ninja", "bin", "DeskMate.exe")
    if not os.path.isfile(exe):
        print("❌ 未找到 DeskMate.exe，先构建：.\\tools\\dev\\build.ps1")
        return 1

    from e2e_test import data_file  # noqa: E402
    crash_dir = data_file("crash")  # D-111
    before = set(os.listdir(crash_dir)) if os.path.isdir(crash_dir) else set()

    # 触发测试崩溃（--crash-probe 是显式钩子，正常运行不受影响）
    p = subprocess.Popen([exe, "--crash-probe"])
    try:
        rc = p.wait(timeout=20)
    except subprocess.TimeoutExpired:
        p.kill()
        print("❌ 探针进程超时未退出（崩溃处理器可能挂起）")
        return 1

    time.sleep(0.5)   # 等 dump 落盘
    after = set(os.listdir(crash_dir)) if os.path.isdir(crash_dir) else set()
    new = after - before
    dumps = [f for f in new if f.endswith(".dmp")]
    notes = [f for f in new if f.endswith(".dmp.txt")]

    ok = True
    if rc == 0:
        print("❌ 探针进程退出码 0（应异常退出）——崩溃钩子未触发")
        ok = False
    else:
        print(f"✅ 探针进程异常退出（退出码 {rc}）")

    if dumps:
        print(f"✅ minidump 已落盘：{dumps[0]}")
    else:
        print("❌ 未生成 minidump（崩溃取证未生效）")
        ok = False

    if notes:
        note = os.path.join(crash_dir, notes[0])
        txt = io.open(note, encoding="utf-8").read()
        if "log:" in txt:
            print(f"✅ 旁注含日志路径：{notes[0]}")
        else:
            print("❌ 旁注缺日志路径")
            ok = False
    else:
        print("❌ 未生成 dump 旁注（.dmp.txt）")
        ok = False

    print("✅ 崩溃取证 PASS" if ok else "❌ 崩溃取证 FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
