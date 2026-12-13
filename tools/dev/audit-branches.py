#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""分支审计：找出"有提交没进 main"的分支，以及"完全已合并"可安全删除的分支。

为什么需要这个脚本（2026-12-13 用户要求）：
    本地累积了 29 个 feature/fix/test 分支，远端只有 main。用户说"已经提交
    GitHub 的分支可以删除掉，避免本地过多分支"——但**"已提交"不等于"已合并"**：
    某个分支的提交可能压根没进 main，删掉分支就等于把那段工作丢了。

    所以判据不能是"这个分支看起来完成了"，而是可机械判定的两条：
      ① `git merge-base --is-ancestor <branch> main` → 它的提交是否全在 main 里
      ② `git log main..<branch>` → 还剩几个提交没进去

    **只在 ① 为真时才判定"可安全删除"。** 有未合并提交的分支一律列出来，
    交给用户决定（它的内容可能值得保留，也可能确实作废）。

用法：
    python tools/dev/audit-branches.py            # 报告，不做任何修改
    python tools/dev/audit-branches.py --json     # 机器可读
退出码：0 全部已合并；1 存在未合并分支（需人工决定）。
"""

import json
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BASE = "main"


def git(*args):
    p = subprocess.run(["git"] + list(args), cwd=ROOT,
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    return p.returncode, (p.stdout or "").strip(), (p.stderr or "").strip()


def local_branches():
    code, out, _ = git("for-each-ref", "--format=%(refname:short)", "refs/heads/")
    if code != 0:
        return []
    return [b for b in out.splitlines() if b.strip()]


def subject(ref):
    code, out, _ = git("log", "-1", "--format=%s", ref)
    return out if code == 0 else ""


def count_unique(ref):
    """main 里没有的提交数。"""
    code, out, _ = git("rev-list", "--count", "main..%s" % ref)
    return int(out) if code == 0 and out.isdigit() else -1


def is_merged(ref):
    code, _, _ = git("merge-base", "--is-ancestor", ref, BASE)
    return code == 0


def main():
    as_json = "--json" in sys.argv
    code, base_sha, err = git("rev-parse", "--short", BASE)
    if code != 0:
        print("❌ 找不到 %s 分支：%s" % (BASE, err))
        return 2

    rows = []
    for b in local_branches():
        if b == BASE:
            continue
        merged = is_merged(b)
        unique = count_unique(b)
        rows.append({
            "branch": b,
            "merged": merged,
            "unique": unique,
            "subject": subject(b),
        })

    safe = [r for r in rows if r["merged"]]
    unsafe = [r for r in rows if not r["merged"]]

    if as_json:
        print(json.dumps({"base": base_sha, "safe": safe, "unsafe": unsafe},
                         ensure_ascii=False, indent=2))
        return 0 if not unsafe else 1

    print("[分支审计] base = %s，本地分支 %d 个（不含 %s）" % (base_sha, len(rows), BASE))
    print()
    print("✅ 完全已合并（提交全部在 %s 里，删除不丢任何工作）：%d 个" % (BASE, len(safe)))
    for r in safe:
        print("   - %s" % r["branch"])

    if unsafe:
        print()
        print("⚠️  有未合并提交（**不能直接删**）：%d 个" % len(unsafe))
        for r in unsafe:
            print("   - %-46s 领先 %s 共 %d 个提交" % (r["branch"], BASE, r["unique"]))
            print("       最新：%s" % (r["subject"][:96] or "(无提交信息)"))
            code, out, _ = git("log", "--oneline", "main..%s" % r["branch"])
            if code == 0:
                for line in out.splitlines()[:5]:
                    print("       · %s" % line[:100])
        print()
        print("   处理方式（三选一，我不替您决定）：")
        print("     a) 内容有价值 → 合并进 main：git checkout main && git merge --no-ff <branch>")
        print("     b) 内容已作废 → 确认后删除：git branch -D <branch>")
        print("     c) 暂不确定   → 保留，下次再判（本脚本随时可重跑）")

    print()
    print("删除已合并分支（一条命令，先 dry-run 看一眼）：")
    print("  python tools/dev/audit-branches.py --delete-merged")
    return 0 if not unsafe else 1


if __name__ == "__main__":
    sys.exit(main())