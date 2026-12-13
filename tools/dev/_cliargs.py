#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""_cliargs.py —— 命令行参数守卫（T-266 / D-48）。

## 为什么需要这个模块

2026-12-13 一天之内，同一个形状的缺陷出现了三次：

| 脚本 | 被吞掉的参数 | 后果 |
|---|---|---|
| `sync-github.ps1` | `-DryRun` | 没有该参数，PowerShell 无 `[CmdletBinding()]` 时**静默丢弃**，差一点对着远端真推了一次 |
| `audit-branches.py` | `--delete-merged` `--dry-run` | 写进了提示语却没写进解析，敲了照常打印报告，"删了 0 个"却不报错 |
| `check-deps/doc-sync/ui-spec/doc-facts` | `--quiet` | 这四个脚本把 `sys.argv[1]` 当**根路径**，于是 `--quiet` 变成了目录名，报"找不到 QML 目录：F:\\--quiet\\ui\\qml" |

第三次的共同点最值得记：**报错信息看起来像产品问题**。
`--quiet` 被当成路径后，输出是"找不到 QML 目录"——我第一反应是去查 QML 目录
是不是丢了，而不是怀疑参数。这类陷阱的成本不在修复，在**误导排查方向**。

之所以抽成模块而不是每个脚本抄三行：抄四份就是第二个不一致的来源，
而"四个脚本参数口径不一致"正是这次的成因。
"""
from __future__ import print_function

import sys


def reject_unknown(argv, allow_flags=(), script_name="", max_positional=1):
    """未知的 `-` 开头参数直接报错退出（退出码 3）。

    :param argv: 含脚本名的完整 sys.argv（本函数自己切掉第 0 项）
    :param allow_flags: 本脚本真正支持的开关元组，如 ("--quiet",)
    :param script_name: 报错信息里显示的名字
    :param max_positional: 最多允许几个位置参数（通常 1 个 = 根目录）

    为什么默认**允许 1 个位置参数**：这些脚本的既有用法是
    `python check-deps.py <root>`，钩子里就是这么调的，不能破坏。
    但多余的第二个位置参数同样要报错——那通常是手滑或拼错。
    """
    args = list(argv)[1:]
    positionals = []
    for a in args:
        if a.startswith("-"):
            if a not in allow_flags:
                name = script_name or "本脚本"
                print("❌ 未知参数：%s" % a, file=sys.stderr)
                if allow_flags:
                    print("   %s 只支持：%s" % (name, "、".join(allow_flags)), file=sys.stderr)
                else:
                    print("   %s 不支持任何开关，只接受一个可选的位置参数（根目录）" % name,
                          file=sys.stderr)
                print("   注：以前未知参数会被静默忽略，那是缺陷不是特性（D-48）",
                      file=sys.stderr)
                return 3
        else:
            positionals.append(a)
    if len(positionals) > max_positional:
        name = script_name or "本脚本"
        print("❌ 位置参数过多（%d 个）：%s" % (len(positionals), " ".join(positionals)),
              file=sys.stderr)
        print("   %s 最多接受 %d 个" % (name, max_positional), file=sys.stderr)
        return 3
    return 0