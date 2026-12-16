#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""任务卡路径白名单门禁（T-950 / C2，架构协作规范规则1）。

防的是什么：多 AI 并行分工时互相覆盖——两个任务同时改同一共享文件，
合并时互相覆盖（架构六大风险之「重复建设与相互覆盖」）。
任务卡声明 paths_allow，门禁比对暂存区 diff，越界即拒。

任务卡格式（docs/dev/tasks/T-###.md，YAML frontmatter）：
    ---
    id: T-950
    paths_allow:
      - tools/dev/**
      - docs/dev/TASKS.md
    ---
    （正文：任务说明）

判据：
  · 从当前分支名提取任务号（feature/T-###-slug）；
  · 有对应任务卡 → 暂存区每个改动文件必须匹配某条 paths_allow glob；
  · 无任务卡 → 跳过（渐进采纳：不强制每个任务都写卡，写了才校验）；
  · main 分支 / 无任务号 → 跳过（合并提交不受此约束）。

用法：
    python tools/dev/check-task-card.py
退出码：0 通过/跳过；1 越界。
"""
import fnmatch
import io
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import _cliargs

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def git(*args):
    r = subprocess.run(["git", "-C", ROOT, *args], capture_output=True, text=True, encoding="utf-8")
    return r.returncode, r.stdout.strip()


def current_task_id():
    code, branch = git("rev-parse", "--abbrev-ref", "HEAD")
    if code != 0:
        return None
    m = re.search(r"T-(\d+)", branch)
    return "T-" + m.group(1) if m else None


def load_card(task_id):
    path = os.path.join(ROOT, "docs", "dev", "tasks", task_id + ".md")
    if not os.path.isfile(path):
        return None
    text = io.open(path, encoding="utf-8").read()
    m = re.match(r"^---\s*\n(.*?)\n---", text, re.S)
    if not m:
        return None
    fm = m.group(1)
    # 简易 YAML：paths_allow 列表项
    allows = re.findall(r"^\s*-\s*(.+?)\s*$", fm, re.M)
    return allows


def staged_files():
    code, out = git("diff", "--cached", "--name-only")
    if code != 0 or not out:
        return []
    return [l.strip().replace("\\", "/") for l in out.split("\n") if l.strip()]


def matches(path, patterns):
    for pat in patterns:
        pat = pat.strip().replace("\\", "/")
        # ** 跨目录匹配：fnmatch 的 * 不跨 /，需特殊处理
        if "**" in pat:
            regex = re.escape(pat).replace(r"\*\*", ".*").replace(r"\*", "[^/]*")
            if re.fullmatch(regex, path):
                return True
        elif fnmatch.fnmatch(path, pat):
            return True
    return False


def main():
    bad = _cliargs.reject_unknown(sys.argv, script_name="check-task-card.py", max_positional=0)
    if bad:
        return bad
    task_id = current_task_id()
    if not task_id:
        print("✅ 任务卡白名单：当前分支无任务号（main/合并），跳过")
        return 0
    allows = load_card(task_id)
    if allows is None:
        print(f"✅ 任务卡白名单：{task_id} 无任务卡（渐进采纳，写了才校验），跳过")
        return 0
    files = staged_files()
    if not files:
        print(f"✅ 任务卡白名单：{task_id} 暂存区无改动")
        return 0
    violations = [f for f in files if not matches(f, allows)]
    if violations:
        print(f"❌ 任务卡 {task_id} 路径越界（以下文件不在 paths_allow 内）：")
        for f in violations:
            print(f"   - {f}")
        print(f"   白名单：{allows}")
        print("   修复：把越界文件移出本次提交，或在任务卡 paths_allow 登记（需评审）")
        return 1
    print(f"✅ 任务卡白名单：{task_id} 暂存区 {len(files)} 个文件均在 paths_allow 内")
    return 0


if __name__ == "__main__":
    sys.exit(main())
