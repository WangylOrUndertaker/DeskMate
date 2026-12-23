# -*- coding: utf-8 -*-
"""report —— 门禁脚本 ✅/❌ 报告输出的单一事实源（T-1019 / D-129）。

fail/ok 此前在 check-doc-sync / check-doc-facts / check-ledger-shard /
check-invariants 各抄一份，输出形态完全一致（两空格缩进 + emoji 前缀）。
收口到这里，保证所有门禁的通过/失败行长得一样，便于钩子 grep 与人工扫读。

注意：只收口"形态一致"的 fail(errors, msg) / ok(msg)。check-gate 的 fail(lines)
是另一种语义（打印拒绝原因并返回 1），不在此列，保持原样。
"""
from __future__ import print_function


def fail(errors, msg):
    """记一条失败并打印 ❌ 行（errors 为调用方累积的错误列表）。"""
    errors.append(msg)
    print("  ❌ " + msg)


def ok(msg):
    """打印一条 ✅ 通过行。"""
    print("  ✅ " + msg)
