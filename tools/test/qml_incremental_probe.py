#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""QML 增量构建回归（T-950 / B8，架构 P2-2 判据）。

验证「改 QML → 增量构建 → 产物含新内容」——T-902/T-917 同构缺陷的回归守卫：
构建系统不知道资源变了，产物过期但测试全绿，是最难发现的一类缺陷。

做法：
  ① 往一个 QML 文件注入一个唯一标记字符串（注释，不影响运行）；
  ② 增量构建（不 clean）；
  ③ 在产物 exe 里搜该标记（qrc 资源被编进 exe）；
  ④ 还原 QML，再增量构建，确认标记消失。

用法：
    python tools/test/qml_incremental_probe.py
退出码：0 = 增量构建正确跟踪 QML 变更；1 = 产物未更新（OBJECT_DEPENDS 失效）。

注意：本脚本会真的改一个 QML 文件并构建两次——跑之前确保工作区干净，
脚本结束会还原。构建用 build.ps1（Release）。
"""
import io
import os
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TARGET = os.path.join(ROOT, "ui", "qml", "ThemeTokens.qml")
EXE = os.path.join(ROOT, "build-ninja", "bin", "DeskMate.exe")
MARKER = "// __QML_INCREMENTAL_PROBE_%d__" % int(time.time())


def build():
    r = subprocess.run(
        ["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass",
         "-File", os.path.join(ROOT, "tools", "dev", "build.ps1")],
        capture_output=True, text=True, cwd=ROOT)
    return r.returncode == 0


def exe_has_marker():
    with open(EXE, "rb") as f:
        data = f.read()
    # qrc 资源以 UTF-8 编进 exe；标记是 ASCII 注释
    return MARKER.encode("utf-8") in data


def main():
    if not os.path.isfile(EXE):
        print("❌ 未找到 exe，先构建")
        return 1
    orig = io.open(TARGET, encoding="utf-8").read()
    if MARKER in orig:
        print("❌ 标记已存在（上次未还原？）")
        return 1
    try:
        # ① 注入标记
        io.open(TARGET, "w", encoding="utf-8", newline="").write(orig + "\n" + MARKER + "\n")
        # ② 增量构建
        if not build():
            print("❌ 注入后构建失败")
            return 1
        # ③ 产物应含标记
        if not exe_has_marker():
            print("❌ 改 QML 后增量构建产物未含新内容——OBJECT_DEPENDS 失效（T-902 回归）")
            return 1
        print("✅ 改 QML → 增量构建 → 产物含新内容")
        return 0
    finally:
        # ④ 还原
        io.open(TARGET, "w", encoding="utf-8", newline="").write(orig)
        build()   # 还原后再构建，确保产物干净
        if exe_has_marker():
            print("⚠ 还原后产物仍含标记（再构建一次）")
            build()


if __name__ == "__main__":
    sys.exit(main())
