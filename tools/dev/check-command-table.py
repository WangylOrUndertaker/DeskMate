#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""命令协议表↔代码 对账门禁（T-961 / D-83，状态一致性根治③）。

防的是什么：TESTING.md 的命令协议表是**手抄** CommandChannel.cpp 的分发分支，
代码加了命令而表忘了补（或反之），表就失真——e2e/调试按表发命令会扑空。
本轮实测代码 34 个命令、表只列 33 个，缺 feishu-disconnect / open-chat /
open-features / feishu-auth-snapshot-selftest 四个（多命令合写一行时正则只抓第一个）。

判据（机械可判定）：
  · 从 CommandChannel.cpp 提取全部命令（cmd == / cmd.startsWith 两种分发写法）；
  · 从 TESTING.md 协议表提取全部被登记的命令（含「A / B / C」合写行的每一个）；
  · 代码有、表无 → FAIL（表漏登）；表有、代码无 → FAIL（表登记了不存在的命令）。
  · 非命令通道的脚本名（--selftest / check-no-console / check-single-instance）
    不在协议表命令集里比对——它们是测试脚本，不是管道命令。

用法：
    python tools/dev/check-command-table.py
退出码：0 一致；1 有缺漏。
"""
import io
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import _cliargs

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# 这些是测试脚本/参数，不是命令通道分发分支，不参与比对
NON_COMMANDS = {"--selftest", "check-no-console", "check-single-instance"}


def read(rel):
    with io.open(os.path.join(ROOT, rel), encoding="utf-8") as f:
        return f.read()


def code_commands():
    """从 CommandChannel.cpp 提取分发命令集。

    T-1011 注册表化后以 reg("name", readonly, handler) 为事实源；
    兼容旧 if 链写法（cmd == / cmd.startsWith）。
    """
    cc = read("core/CommandChannel.cpp")
    cmds = set(re.findall(r'reg\("([a-z-]+)",', cc))
    cmds |= set(re.findall(r'cmd == QStringLiteral\("([a-z-]+)"\)', cc))
    cmds |= set(re.findall(r'cmd\.startsWith\(QStringLiteral\("([a-z-]+)"\)\)', cc))
    return cmds


def table_commands():
    """从 TESTING.md 协议表提取被登记的命令集。

    协议表行形如：
      | `activate`（或空行） | ... |
      | `open-settings` / `open-features` / `open-chat` | ... |
      | `todo-say\\|<整句话>` | ... |
    一行可能合写多个命令（用 / 分隔），每个都要抓——原人工核对只抓第一个会漏。
    只取「命令协议表」段（**本地命令通道协议** 到下一个 ## 之间），避免把
    断言表/其它表里的反引号词误当命令。
    """
    tt = read("docs/test/TESTING.md")
    start = tt.find("本地命令通道协议")
    if start < 0:
        return set()
    # 协议表段到下一个二级标题或文件尾
    end = tt.find("\n## ", start)
    seg = tt[start:end] if end > start else tt[start:]
    cmds = set()
    for line in seg.split("\n"):
        if not line.startswith("|"):
            continue
        first_cell = line.split("|")[1] if "|" in line else ""
        # 抓首格里所有反引号包裹的命令名（含合写行的每一个）
        for m in re.finditer(r"`([a-z][a-z-]*)", first_cell):
            name = m.group(1)
            if name not in NON_COMMANDS:
                cmds.add(name)
    return cmds


def check():
    code = code_commands()
    table = table_commands()
    missing = sorted(code - table)      # 代码有、表无
    extra = sorted(table - code)        # 表有、代码无
    errors = []
    if missing:
        errors.append(f"协议表漏登命令（代码有、TESTING 表无）：{'、'.join(missing)}")
    if extra:
        errors.append(f"协议表登记了不存在的命令（表有、代码无）：{'、'.join(extra)}")
    if errors:
        print("❌ 命令协议表与代码不一致：")
        for e in errors:
            print(f"   - {e}")
        print(f"   代码命令 {len(code)} 个 / 表登记 {len(table)} 个。"
              f"以 core/CommandChannel.cpp 为准补 TESTING.md 协议表。")
        return 1
    print(f"✅ 命令协议表与代码一致（{len(code)} 个命令全登记，无多余）")
    return 0


def main():
    bad = _cliargs.reject_unknown(sys.argv, script_name="check-command-table.py",
                                  max_positional=0)
    if bad:
        return bad
    return check()


if __name__ == "__main__":
    sys.exit(main())