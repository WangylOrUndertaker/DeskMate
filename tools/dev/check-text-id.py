#!/usr/bin/env python
# -*- coding: utf-8 -*-
r"""文案 key 化门禁（D-112 / T-995）：界面文案必须走 translate.json 的 key。

规则（全部为硬门禁，FAIL 返回 1）：
  T1  ui/qml/**/*.qml 的代码（剥注释）里不得出现中文字符（界面文案一律
      `tr.id("#000001")`）；确需豁免时在同行或上一行写
      `// text-id-allow: <≥6字理由>`。
  T2  QML 里 `tr.id("#xxxxxx")` 引用的 key 必须在 ui/assets/translate.json
      存在且 value 非空；key 形态必须是 `#` + 6 位数字。
  T3  translate.json 必须是扁平 `{key: value}`：key 为 `#\d{6}`、value 为
      非空字符串、无重复 key、占位符只允许 `%1`~`%9`。
  T4  ui/qml 下禁止再使用 `qsTr(`（文案由 tr.id 提供，不走 Qt 翻译函数）。
  T5  C++ 里 `TextBridge::t("#xxxxxx")` 引用的 key 必须存在且非空
      （防悬空 key；新增 C++ 界面字须同时补 translate.json 条目）。

用法：python tools/dev/check-text-id.py [根目录]
退出码：0 通过 / 1 违规 / 2 结构问题（找不到文件） / 3 参数错误
"""
from __future__ import print_function

import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import _cliargs

KEY_RE = re.compile(r"^#\d{6}$")
TR_ID_RE = re.compile(r'tr\.id\(\s*"([^"]*)"\s*\)')
CPP_KEY_RE = re.compile(r'TextBridge::t\(\s*"([^"]*)"\s*\)')
CJK_RE = re.compile(r"[\u4e00-\u9fff\u3000-\u303f\uff00-\uffef]")
ALLOW_RE = re.compile(r"text-id-allow\s*[:：]\s*\S.{5,}")
ENV_VAR_RE = re.compile(r"%[A-Za-z_][A-Za-z0-9_]*%")


def strip_qml_comment(line):
    """剥掉行内 `//` 注释（忽略字符串内部的 `//`）。"""
    out = []
    in_str = False
    esc = False
    i = 0
    while i < len(line):
        c = line[i]
        if in_str:
            out.append(c)
            if esc:
                esc = False
            elif c == "\\":
                esc = True
            elif c == '"':
                in_str = False
            i += 1
            continue
        if c == '"':
            in_str = True
            out.append(c)
            i += 1
            continue
        if c == "/" and i + 1 < len(line) and line[i + 1] == "/":
            break
        out.append(c)
        i += 1
    return "".join(out)


def strip_block_comments(lines):
    """把 /* ... */ 跨行块注释替换为空格（保留行数）。"""
    out = []
    in_block = False
    for line in lines:
        buf = []
        i = 0
        while i < len(line):
            if in_block:
                if line[i:i + 2] == "*/":
                    in_block = False
                    i += 2
                else:
                    i += 1
                continue
            if line[i:i + 2] == "/*":
                in_block = True
                i += 2
                continue
            if line[i:i + 2] == "//":
                buf.append(line[i:])
                break
            buf.append(line[i])
            i += 1
        out.append("".join(buf))
    return out


def has_allow(lines, idx):
    for probe in (idx, idx - 1):
        if 0 <= probe < len(lines) and ALLOW_RE.search(lines[probe]):
            return True
    return False


def load_translate(root, errors):
    path = os.path.join(root, "ui", "assets", "translate.json")
    if not os.path.isfile(path):
        errors.append("缺少文案表 ui/assets/translate.json（D-112：界面文案唯一事实源）")
        return None
    try:
        with open(path, encoding="utf-8") as f:
            pairs = json.load(f, object_pairs_hook=lambda kv: kv)
    except Exception as e:  # noqa: BLE001 - 坏 JSON 必须报到门禁里
        errors.append(f"translate.json 不是合法 JSON：{e}")
        return None
    if not isinstance(pairs, list):
        errors.append("translate.json 顶层必须是扁平对象 { \"#000001\": \"…\" }")
        return None
    table = {}
    for k, v in pairs:
        if not isinstance(k, str) or not KEY_RE.match(k):
            errors.append(f"translate.json 的 key 形态不合法：{k!r}（应为 # + 6 位数字）")
            continue
        if k in table:
            errors.append(f"translate.json 重复 key：{k}")
            continue
        if not isinstance(v, str) or not v.strip():
            errors.append(f"translate.json 的 {k} value 必须是非空字符串")
            continue
        env_spans = [(m.start(), m.end()) for m in re.finditer(ENV_VAR_RE, v)]
        for m in re.finditer(r"%", v):
            i = m.start()
            if any(a <= i < b for a, b in env_spans):
                continue  # 字面量 %LOCALAPPDATA% 这类环境变量，不是占位符
            nxt = v[i + 1:i + 2]
            if not nxt:
                errors.append(f"translate.json 的 {k} 以孤立 % 结尾（占位符只允许 %1~%9）")
            elif nxt.isdigit() and 1 <= int(nxt) <= 9:
                continue
            elif nxt == "%":
                continue
            else:
                errors.append(
                    f"translate.json 的 {k} 含非法占位符 %{nxt}（只允许 %1~%9；"
                    f"字面量百分号请写成 %%）")
        table[k] = v
    if not table:
        errors.append("translate.json 没有任何有效条目")
    return table


def qml_files(root):
    qml_dir = os.path.join(root, "ui", "qml")
    out = []
    for dirpath, dirnames, filenames in os.walk(qml_dir):
        dirnames[:] = sorted(d for d in dirnames if d != "__pycache__")
        for fn in sorted(filenames):
            if fn.endswith(".qml"):
                out.append(os.path.join(dirpath, fn))
    return out


def check_qml(root, table, errors, stats):
    qml_dir = os.path.join(root, "ui", "qml")
    if not os.path.isdir(qml_dir):
        errors.append(f"找不到 QML 目录：{qml_dir}")
        return
    for path in qml_files(root):
        rel = os.path.relpath(path, root).replace(os.sep, "/")
        with open(path, encoding="utf-8", errors="replace") as f:
            lines = f.read().split("\n")
        lines = strip_block_comments(lines)
        for i, raw in enumerate(lines):
            body = strip_qml_comment(raw)
            if CJK_RE.search(body) and not has_allow(lines, i):
                errors.append(
                    f"{rel}:{i+1} T1 QML 代码含中文文案 —— 必须改用 tr.id(\"#xxxxxx\")"
                    f"（文案录进 ui/assets/translate.json，D-112）")
            if "qsTr(" in body:
                errors.append(f"{rel}:{i+1} T4 QML 不得再用 qsTr( —— 文案由 tr.id 提供")
            for m in TR_ID_RE.finditer(body):
                key = m.group(1)
                stats["qml_refs"] += 1
                if not KEY_RE.match(key):
                    errors.append(f"{rel}:{i+1} T2 文案 key 形态不合法：{key!r}")
                elif table is not None and key not in table:
                    if not has_allow(lines, i):
                        errors.append(
                            f"{rel}:{i+1} T2 引用了 translate.json 不存在的 key：{key}")
                elif table is not None:
                    stats["used"].add(key)


def check_cpp(root, table, errors, stats):
    scan_dirs = ["app", "core", "platform", "features", "integration", "interfaces"]
    for d in scan_dirs:
        base = os.path.join(root, d)
        if not os.path.isdir(base):
            continue
        for dirpath, dirnames, filenames in os.walk(base):
            dirnames[:] = sorted(x for x in dirnames if x != "__pycache__")
            for fn in sorted(filenames):
                if not fn.endswith((".cpp", ".h")):
                    continue
                path = os.path.join(dirpath, fn)
                rel = os.path.relpath(path, root).replace(os.sep, "/")
                with open(path, encoding="utf-8", errors="replace") as f:
                    text = f.read()
                cpp_lines = text.split("\n")
                for m in CPP_KEY_RE.finditer(text):
                    key = m.group(1)
                    stats["cpp_refs"] += 1
                    line = text.count("\n", 0, m.start()) + 1
                    if not KEY_RE.match(key):
                        errors.append(f"{rel}:{line} T5 文案 key 形态不合法：{key!r}")
                    elif table is not None and key not in table:
                        if not has_allow(cpp_lines, line - 1):
                            errors.append(
                                f"{rel}:{line} T5 引用了 translate.json 不存在的 key：{key}")
                    elif table is not None:
                        stats["used"].add(key)


def main():
    bad = _cliargs.reject_unknown(sys.argv, script_name="check-text-id.py")
    if bad:
        return bad
    root = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else ".")
    errors = []
    stats = {"qml_refs": 0, "cpp_refs": 0, "used": set()}
    print("[文案 key 化] T1~T5 静态检查（D-112 / T-995）")
    table = load_translate(root, errors)
    if table is None:
        print(f"\n❌ 发现 {len(errors)} 处文案 key 化违规：")
        for e in errors:
            print(f"   - {e}")
        return 1
    check_qml(root, table, errors, stats)
    check_cpp(root, table, errors, stats)
    if errors:
        print(f"\n❌ 发现 {len(errors)} 处文案 key 化违规：")
        for e in errors:
            print(f"   - {e}")
        print("\n规则（D-112）：界面文案一律走 key —— QML 写 tr.id(\"#xxxxxx\")，")
        print("C++ 写 TextBridge::t(\"#xxxxxx\")，文案录入 ui/assets/translate.json。")
        print("确需豁免时在同行/上一行写 `// text-id-allow: <≥6字理由>`。")
        return 1
    unused = sorted(set(table) - stats["used"])
    print(f"  ✅ translate.json {len(table)} 条：QML 引用 {stats['qml_refs']} 处、"
          f"C++ 引用 {stats['cpp_refs']} 处、命中 {len(stats['used'])} 条")
    if unused:
        print(f"  ℹ  表内未引用 {len(unused)} 条：{', '.join(unused[:8])}"
              f"{' …' if len(unused) > 8 else ''}")
    print("\n✅ 文案 key 化门禁通过（QML 零中文文案 / 无 qsTr / key 全部可解析）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
