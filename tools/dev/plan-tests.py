# -*- coding: utf-8 -*-
"""按改动选择测试范围（D-89 / T-971 重写，源 T-221 用户提出）。

事实源 = tools/dev/assertion_registry.py（档位/触发路径/串行区/退役）。
本脚本只负责把"该跑哪些"算出来并给出可复制命令，不各抄一份映射。

三档：
  A 档核心契约：任何产品代码改动必跑（静默失效兜底）。
  B 档影响触发：改到对应代码才跑。
  必跑集 = A 档 ∪ 改动命中的 B 档；碰串行区/共享接线 → 升级全量。

环境检查（无控制台/单实例）按日摊销（D-89），不在本脚本范围推导内——
由 selftest.ps1 / check-gate envcheck 当日复用。
"""
from __future__ import print_function

import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import assertion_registry as reg

ROOT = reg.ROOT

DOC_ONLY = [".md", ".html", ".txt"]
NOT_PRODUCT = ["tools/", "docs/", "installer/", ".gitignore"]


def _git_paths(args):
    cmd = ["git", "-c", "core.quotepath=false"] + args
    r = subprocess.run(cmd, cwd=ROOT, capture_output=True)
    out = r.stdout.decode("utf-8", errors="replace")
    return [p.replace("\\", "/") for p in out.split("\0") if p.strip()]


def changed_files():
    files = set()
    try:
        files.update(_git_paths(["diff", "--name-only", "-z", "HEAD"]))
        files.update(_git_paths(["ls-files", "--others", "--exclude-standard", "-z"]))
        files.update(_git_paths(["diff", "--name-only", "-z", "main...HEAD"]))
    except Exception as e:
        print("WARN: git 读取失败：%s" % e)
    return files


def is_product(f):
    return (f.endswith((".cpp", ".h", ".qml", ".qrc"))
            or os.path.basename(f) == "CMakeLists.txt")


def plan(files):
    """返回 (必跑集编号列表, 是否纯文档, 是否串行区升级)。"""
    files = [f.replace("\\", "/") for f in files]
    product = [f for f in files if is_product(f)]
    if not product:
        return [], True, False
    serial = reg.is_serial(product)
    required = reg.required_set(product)
    return required, False, serial


def main():
    files = changed_files()
    if not files:
        print("工作区干净（与 HEAD/main 无差异）→ 没必要跑任何东西")
        return 0

    required, doc_only, serial = plan(files)

    print("改动的文件（%d）：" % len(files))
    for f in sorted(files):
        print("  · %s" % f)
    print("")

    if doc_only:
        print("判定：纯文档/工具改动 → 只需文档同步检查，不跑行为断言")
        print("命令： python tools/dev/check-doc-sync.py . && python tools/dev/gen-html-docs.py --check")
        return 0

    es = ",".join("E%d" % n for n in required)
    if serial:
        print("判定：碰串行区/共享接线 → **升级全量**（防跨功能干扰漏检，D-89）")
        print("命令： .\\tools\\dev\\selftest.ps1 -Full")
    else:
        core_n = len(reg.CORE)
        b_n = len(required) - core_n
        print("判定：必跑集 = A 档核心契约 %d 条 + B 档命中 %d 条 = %d 条" % (core_n, b_n, len(required)))
        print("  必跑集：%s" % es)
        print("命令（自动定向，core 恒跑）： .\\tools\\dev\\selftest.ps1")
        print("或显式定向： .\\tools\\dev\\selftest.ps1 -Only %s" % es)
    print("")
    print("环境检查（无控制台/单实例）按日摊销：当日首次产品提交跑一次，当日复用。")
    print("发版/架构变更：.\\tools\\dev\\selftest.ps1 -Full + python tools/test/e2e_test.py")
    return 0


if __name__ == "__main__":
    sys.exit(main())
