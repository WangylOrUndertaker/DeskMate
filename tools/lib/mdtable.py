# -*- coding: utf-8 -*-
"""mdtable —— Markdown 台账表格解析的单一事实源（T-1019 / D-129）。

split_md_row 此前在 5 个脚本里各抄一份（check-doc-sync / check-doc-facts /
check-ledger-shard / deliver-task / shard-ledger），字节级一致——正是"同一口径
多份副本"的典型。收口到这里，改一处全体生效。

语义（与原实现完全一致）：`\\|` 是转义竖线，归入当前列内容，不是列分隔符。
T-288 曾因此踩坑：描述列里的 C++ `||` 被裸 split("|") 当成两个分隔符，
后面所有列整体错位。判据没覆盖到的格式错误等于没有检查。
"""
from __future__ import print_function

import re


def split_md_row(line):
    """按 Markdown 语义拆分表格行，返回各列（已 strip）。"""
    s = line.strip()
    if s.startswith("|"):
        s = s[1:]
    if s.endswith("|") and not s.endswith("\\|"):
        s = s[:-1]
    parts, cur, i = [], "", 0
    while i < len(s):
        if s[i] == "\\" and i + 1 < len(s) and s[i + 1] == "|":
            cur += "|"
            i += 2
            continue
        if s[i] == "|":
            parts.append(cur.strip())
            cur = ""
            i += 1
            continue
        cur += s[i]
        i += 1
    parts.append(cur.strip())
    return parts


def parse_table_rows(text, id_re):
    """取首列匹配 id_re 的表格行，返回 [列列表]。

    首列可能是删除线形式 `~~C4~~`（已移除但保留记录），先去掉 `~~` 再匹配，
    否则会静默漏行——check-doc-facts 初版曾把 58 行算成 57 行。
    """
    rows = []
    for line in text.split("\n"):
        line = line.strip()
        if not line.startswith("|"):
            continue
        cells = [c.strip() for c in line.strip("|").split("|")]
        if not cells:
            continue
        first = cells[0].replace("~~", "").strip()
        if re.match(id_re, first):
            rows.append(cells)
    return rows
