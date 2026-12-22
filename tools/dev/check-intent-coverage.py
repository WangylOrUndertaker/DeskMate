#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""意图触发词覆盖门禁（T-932 / T-942 / D-79，REQ-004 验收 4/5）。

防的是什么：
    加一个触发词到词表但**不加用例，门禁全绿**——失败会静默出现在用户侧，
    而测试永远显示 PASS。原来「明早/今晚/下周一/每个周一」4 条静默抽错就是这么漏的。

两条判据：
    ① 待办动作词表（TodoIntent.cpp actionWords）里每个词，
       在 todo_intent_test.cpp 里必须有至少一条用例含它。
    ② 飞书能力表（FeishuCapabilities.cpp）里每个能力的每个 keyword，
       在 verify_feishu*.py 或 unit_tests.cpp 里必须有覆盖（关键词出现在测试文本中）。

反向验证（必须）：
    只验「加了会不会红」不够，还要验「不加的时候是不是绿」——否则会写出一个
    恒红的门禁被人直接注释掉。本脚本 --self-check 模式注入一个假触发词，
    必须 FAIL；删掉后必须 PASS。

用法：
    python tools/dev/check-intent-coverage.py            # 正常校验
    python tools/dev/check-intent-coverage.py --self-check  # 反向验证（注入假词必 FAIL）
退出码：0 全覆盖；1 有未覆盖触发词。
"""

import io
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import _cliargs

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def read(rel):
    with io.open(os.path.join(ROOT, rel), encoding="utf-8") as f:
        return f.read()


def todo_action_words():
    """从 TodoIntent.cpp 的 actionWords() 提取动作词。"""
    src = read("integration/TodoIntent.cpp")   # T-1012 下沉 integration
    # 定位 actionWords 函数体里的 QStringLiteral("...") 列表
    m = re.search(r"actionWords\(\)\s*\{(.*?)\}", src, re.S)
    if not m:
        return []
    body = m.group(1)
    return re.findall(r'QStringLiteral\("([^"]+)"\)', body)


def feishu_keywords():
    """从 FeishuCapabilities.cpp 能力表提取 keywords 字段（第 5 个字段）。

    能力表结构：id / displayName / description / scopes / keywords / requiresRange / readOnly。
    只取 feishuCapabilities() 函数体内的能力块，**排除 isFeishuStatusQuery 的状态词**
    （那是另一个函数的词表，不属能力触发词）。
    """
    src = read("integration/FeishuCapabilities.cpp")
    # 截取 feishuCapabilities() 函数体（到第一个 return table; 之后的 }）
    m = re.search(r"feishuCapabilities\(\)\s*\{(.*?)return table;", src, re.S)
    if not m:
        return []
    body = m.group(1)
    kws = []
    # 每个能力块：{ id, displayName, description, {scopes}, {keywords}, bool, bool }
    # keywords 是第二个 { ... } 组（第一个是 scopes，含 :）
    for block in re.findall(r"\{[^{}]*\{[^{}]*\}[^{}]*\{([^{}]*)\}[^{}]*\}", body, re.S):
        for w in re.findall(r'QStringLiteral\("([^"]+)"\)', block):
            kws.append(w)
    return sorted(set(kws))


def test_corpus():
    """收集所有测试文本（todo_intent_test + unit_tests + verify_feishu*）。"""
    corpus = []
    for rel in ("tools/test/todo_intent_test.cpp", "tools/test/unit_tests.cpp"):
        if os.path.exists(os.path.join(ROOT, rel)):
            corpus.append(read(rel))
    for fn in os.listdir(os.path.join(ROOT, "tools/test")):
        if fn.startswith("verify_feishu") and fn.endswith(".py"):
            corpus.append(read(os.path.join("tools/test", fn)))
    return "\n".join(corpus)


def check(self_check=False):
    errors = []
    corpus = test_corpus()

    actions = todo_action_words()
    if self_check:
        actions = actions + ["__假触发词__"]   # 注入假词，必须 FAIL

    for w in actions:
        if w not in corpus:
            errors.append(f"待办动作词「{w}」在测试语料中无用例覆盖")

    kws = feishu_keywords()
    for w in kws:
        if w not in corpus:
            errors.append(f"飞书关键词「{w}」在测试语料中无覆盖")

    if errors:
        print("❌ 意图触发词覆盖不足：")
        for e in errors:
            print(f"   - {e}")
        print("修复：在 todo_intent_test.cpp / unit_tests.cpp / verify_feishu*.py 补对应用例。")
        return 1

    print(f"✅ 意图触发词覆盖：待办动作词 {len(actions)} 个、飞书关键词 {len(kws)} 个均有用例")
    return 0


if __name__ == "__main__":
    bad = _cliargs.reject_unknown(sys.argv, allow_flags=("--self-check",),
                                  script_name="check-intent-coverage.py", max_positional=0)
    if bad:
        sys.exit(bad)
    self_check = "--self-check" in sys.argv
    sys.exit(check(self_check))
