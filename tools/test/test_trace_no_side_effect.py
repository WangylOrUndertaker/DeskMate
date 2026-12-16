#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""豁免留痕回归测试（T-968 / D-86）。

挡的是两个**已经真实发生过**的 bug，不是假想：

① **留痕死循环**：`[direct-main]` 豁免在 commit-msg 阶段往 `docs/DIRECTIVES.md`
   追加留痕。commit-msg 跑在提交生成**之前**，写进去的内容进不了本次提交 →
   提交完成后工作区变脏 → `branch.ps1` 要求干净才能建分支 → 只能再提交一次
   消账 → 那次若带标记又写一行。历史上已产生 3 次纯补账提交
   （f38550f / a4413f1 / aad1bb8）。
   判据不能只验"函数被删了"——要验**跑完之后工作区没被改**。

② **理由抓取越行**：原正则 `\\[direct-main\\]\\s*[:：]?\\s*(.+)` 里 `\\s` 含换行，
   标记写在行尾时会越过行尾把正文第一句当理由。实测把
   "四项交互均已自动化验证（E28~E31…）" 记成了豁免理由，还断在半截。
   纯校验不会报错（长度够 6 字就放行），所以只能靠用例锁。

用法：python tools/test/test_trace_no_side_effect.py
退出码：0 全部通过。
"""
import io
import os
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "dev"))

import importlib.util

_spec = importlib.util.spec_from_file_location(
    "check_gate", os.path.join(ROOT, "tools", "dev", "check-gate.py"))
check_gate = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(check_gate)

extract = check_gate.extract_direct_main_reason

fails = []


def check(no, ok, desc):
    print(f"  {'✅' if ok else '❌'} T{no} {desc}")
    if not ok:
        fails.append(no)


def main():
    print("[T-968] 豁免留痕回归")

    # ---- ① 理由抓取：同行 + 显式分隔符 ----
    cases_same_line = [
        ("docs(x): y [direct-main] 紧急修复安装包脚本笔误", "紧急修复安装包脚本笔误"),
        ("fix: x [direct-main]: 冒号写法也应识别", "冒号写法也应识别"),
        ("fix: x [direct-main]= 等号写法也应识别", "等号写法也应识别"),
        ("fix: x [direct-main]：全角冒号", "全角冒号"),
    ]
    ok = all(extract(m) == e for m, e in cases_same_line)
    check(1, ok, "标记与理由同行且带分隔符时精确取出理由")

    # ---- ② 绝不回落下一行（这是真 bug 所在）----
    # 「标记写在行尾、正文在下面」是最常见的写法。旧实现会回落到下一行，
    # 把正文第一句当理由。新实现必须返回空串，让调用方按 <6 字拒绝。
    # ⚠ 这条断言的方向是"必须取不到"，不是"必须取到正确内容"——
    #   第一版修法就是改成"取下一非空行"，结果一字不差地重犯了同一个错。
    msg_trailing = "docs(T-967): 状态改已交付 [direct-main]\n\n四项交互均已自动化验证\n"
    got = extract(msg_trailing)
    check(2, got == "",
          f"标记在行尾时不得把正文首句当理由，应返回空串（实得：{got!r}）")

    msg_gap = "fix: x [direct-main]\n\n\n   真正的理由在这里\n"
    got = extract(msg_gap)
    check(3, got == "", f"同样不得跨行找理由（实得：{got!r}）")

    # ---- ③ 无理由 ----
    check(4, extract("fix: x [direct-main]\n") == "",
          "只有标记没有理由时返回空串（交由调用方按 <6 字拒绝）")
    check(5, extract("fix: x 没有标记\n理由行\n") == "",
          "没有标记时返回空串")

    # ---- ④ 留痕零副作用（核心：挡死循环）----
    # 跑一次真实的豁免校验，然后比对工作区文件是否被动过。
    # 做法：在临时目录造一个假 DIRECTIVES，把 ROOT 指过去——但 ROOT 是模块常量，
    # 所以改用"记录文件 mtime + 内容哈希"的方式，直接对真仓库断言。
    target = os.path.join(ROOT, "docs", "DIRECTIVES.md")
    before = None
    if os.path.isfile(target):
        with io.open(target, encoding="utf-8") as f:
            before = f.read()

    # 造一个临时提交信息文件，走 commit-msg 那条真实路径
    tmp = os.path.join(ROOT, ".git", "TEST_MSG_T968")
    os.makedirs(os.path.dirname(tmp), exist_ok=True)
    with io.open(tmp, "w", encoding="utf-8", newline="") as f:
        f.write("fix: 测试 [direct-main] 这是用于验证留痕零副作用的理由\n")
    try:
        rc = check_gate.check_branch(tmp)
    finally:
        if os.path.exists(tmp):
            os.remove(tmp)

    after = None
    if os.path.isfile(target):
        with io.open(target, encoding="utf-8") as f:
            after = f.read()

    # 在当前分支（fix/*）上 check_branch 会直接放行、根本不进 main 分支，
    # 所以这里额外做一次"纯函数层面"的验证：确认没有写文件的调用点残留。
    src = io.open(os.path.join(ROOT, "tools", "dev", "check-gate.py"),
                  encoding="utf-8").read()
    no_writer = "_record_direct_main" not in src
    check(6, no_writer, "check-gate.py 已无写台账函数（_record_direct_main 已删）")

    # 更强的判据：DIRECTIVES 在跑完校验后内容不变
    check(7, before == after,
          "跑完豁免校验后 DIRECTIVES.md 内容零变化（不再弄脏工作区）")

    # 推送侧同类：确认不再写 DIRECTIVES
    psrc = io.open(os.path.join(ROOT, "tools", "dev", "push_gate.py"),
                   encoding="utf-8").read()
    check(8, 'docs", "DIRECTIVES.md' not in psrc,
          "push_gate.py 不再写 DIRECTIVES（改落 .git 内日志）")

    print()
    if fails:
        print(f"❌ {len(fails)} 项失败：{fails}")
        return 1
    print("✅ 全部通过：理由抓取正确 + 留痕零副作用")
    return 0


if __name__ == "__main__":
    sys.exit(main())