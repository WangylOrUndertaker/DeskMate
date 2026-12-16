#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""操作指引三锚点对账门禁（T-965 / D-84，P1-1 根治）。

防的是什么：代码重构（拆文件/迁移）后，入口文档的**操作指引**仍指向旧文件位置，
新 AI 照指引去改错文件——「改了半天没效果」（ICONS.md 记录过的同构坑）。
本轮实测：GUIDE 断言区写 main.cpp（实际 selftest.cpp，T-937 拆出）、
注入写 main.cpp（实际 Bootstrap.cpp，T-947 拆出）。D-83 对账了状态/能力/命令，
但「操作指引所述文件位置」这类副本仍无门禁——本脚本把它纳入
「凡文档写的、能在代码验证的事实，必须有对账脚本」（铁律17 D-83 原则）。

三锚点（高频操作指引 + 代码签名唯一可 grep）：
  ① 断言区：文档说「断言（在 X.cpp）」→ X.cpp 必须含 runSelfTest 定义或 check( 断言。
  ② 注入：文档说「setContextProperty（在 X.cpp）」→ X.cpp 必须含 setContextProperty。
  ③ 组合根：文档说「组合根在 X.cpp / setupExtensions 在 X.cpp」→ X.cpp 必须含
     ::setupExtensions 定义（组合根装配签名）。

判据（机械可判定）：
  · 从代码确定每个锚点的**真实文件**（grep 签名，取定义处）；
  · 从 GUIDE/WORKFLOW/ARCHITECTURE 提取「锚点关键词 + 邻近文件名」的指引句；
  · 指引所述文件名 != 真实文件 → FAIL。
  · 历史叙述（含「拆出/从 main.cpp/以前/原/T-xxx」）豁免——讲迁移历史不算现行指引。
  · 否定句（「不在 X.cpp」）豁免——那是纠错说明，不是指引去 X。

用法：
    python tools/dev/check-guide-anchors.py
退出码：0 一致；1 有漂移。
"""
import io
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import _cliargs

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

SCAN_DOCS = ("AI_WORK_GUIDE.md", "docs/dev/WORKFLOW.md", "docs/dev/ARCHITECTURE.md")

# 历史叙述标记：讲迁移/过去的行豁免（不是现行指引）
# 注意：不能用裸「→」——GUIDE 操作流程句普遍用「→」连接步骤（L349 整行都是→），
# 会把现行指引误豁免。只用精确历史短语。
HIST = ("拆出", "从 main.cpp", "从main.cpp", "以前", "原先", "原来", "历史",
        "T-937", "T-947", "曾", "旧名", "→ E1~", "当年", "最初")


def read(rel):
    with io.open(os.path.join(ROOT, rel), encoding="utf-8") as f:
        return f.read()


def find_code_file(signature, dirs=("app", "core")):
    """grep 代码签名，返回含该签名的文件相对路径集合（取定义/调用处）。"""
    hits = set()
    for d in dirs:
        base = os.path.join(ROOT, d)
        if not os.path.isdir(base):
            continue
        for root, _, files in os.walk(base):
            for fn in files:
                if not fn.endswith((".cpp", ".h")):
                    continue
                p = os.path.join(root, fn)
                with io.open(p, encoding="utf-8") as f:
                    if signature in f.read():
                        hits.add(os.path.relpath(p, ROOT).replace(os.sep, "/"))
    return hits


def anchors():
    """三锚点的真实文件（代码签名确定）。

    返回 [(锚点名, 真实文件basename集合, 文档关键词正则)]。
    用 basename 比对——文档可能写 app/selftest.cpp 或 selftest.cpp，都算对。
    """
    out = []
    # ① 断言区：runSelfTest 定义所在文件（selftest.cpp）
    f1 = find_code_file("void runSelfTest")
    out.append(("断言区", {os.path.basename(x) for x in f1},
                re.compile(r"断言[（(]在?\s*`?([\w/]+\.cpp)`?|断言区[^。\n]{0,20}?`?([\w/]+\.cpp)`?")))
    # ② 注入：setContextProperty 所在文件（Bootstrap.cpp）
    f2 = find_code_file("setContextProperty")
    out.append(("注入", {os.path.basename(x) for x in f2},
                re.compile(r"setContextProperty[^\n]{0,40}?在\s*`?([\w/]+\.cpp)`?")))
    # ③ 组合根：::setupExtensions 定义所在文件（AppCore.cpp）
    f3 = find_code_file("::setupExtensions")
    out.append(("组合根", {os.path.basename(x) for x in f3},
                re.compile(r"组合根在\s*`?([\w/]+\.cpp)`?|`?([\w/]+\.cpp)`?\s*的\s*`?setupExtensions")))
    return out


def check():
    errors = []
    anch = anchors()
    for rel in SCAN_DOCS:
        try:
            text = read(rel)
        except OSError:
            continue
        for ln, line in enumerate(text.split("\n"), 1):
            # 历史叙述豁免
            if any(mk in line for mk in HIST):
                continue
            for name, real_files, pat in anch:
                for m in pat.finditer(line):
                    claimed = next((g for g in m.groups() if g), None)
                    if not claimed:
                        continue
                    claimed_base = os.path.basename(claimed)
                    # 否定句豁免：「不在 X.cpp」是纠错，不是指引
                    pre = line[max(0, m.start()-3):m.start()]
                    if "不在" in pre or "不是" in pre:
                        continue
                    if claimed_base not in real_files:
                        errors.append(
                            f"{rel}:{ln} [{name}] 指引说在 {claimed}，"
                            f"代码实际在 {sorted(real_files)}：{line.strip()[:55]}")
    if errors:
        print("❌ 操作指引文件位置与代码不一致：")
        for e in errors:
            print(f"   - {e}")
        print("   修复：把指引所述文件位置改为代码实际所在（重构后须同步指引）。")
        return 1
    print(f"✅ 操作指引三锚点与代码一致（断言区/注入/组合根，{len(SCAN_DOCS)} 份文档）")
    return 0


def main():
    bad = _cliargs.reject_unknown(sys.argv, script_name="check-guide-anchors.py",
                                  max_positional=0)
    if bad:
        return bad
    return check()


if __name__ == "__main__":
    sys.exit(main())