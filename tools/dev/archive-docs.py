#!/usr/bin/env python3
"""历史文档归档迁移工具（D-120 / T-1004，一次性基建脚本）。

目标（用户）：后期 AI 通过索引按需查询，不需要的内容根本不进上下文。
把「已完成」的整份历史文档迁 docs/archive/ 分类子目录，原位置留索引指针；
「未完成」的留外头。所有交叉引用自动同步改指针，门禁认归档路径。

三类（子命令）：
  requirements  已交付需求单 → archive/requirements/，ROADMAP 索引改指针；
                活跃（未交付）需求单 + REQ-POOL + TEMPLATE 留外头。
  tasks         已交付历史任务卡 → archive/tasks/，保留最近 1 张供 R3 校验；
                TASKS 主表指针 + 任务卡互引同步改指向归档。
  plans         已完成 PLAN-D-xx → archive/plans/，引用处改指针；未完成的留外头。
  all           依次执行三类。
  --dry-run     只打印会搬什么与改哪些指针，不写文件。

判定「已完成」：
  · 需求单：ROADMAP 第四节索引表状态列含「已交付」。
  · 任务卡：TASKS 主表对应任务状态 = 已交付（保留编号最大的一张不搬，供 R3）。
  · PLAN：对应任务（文件头 T-###）状态 = 已交付。

退出码：0 成功；1 有错误；2 环境/参数问题。
"""
import io
import os
import re
import sys
import glob
import shutil

import _cliargs

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ARCHIVE = os.path.join(ROOT, "docs", "archive")


def read(path):
    with io.open(path, "r", encoding="utf-8") as f:
        return f.read()


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with io.open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def task_status_map():
    """TASKS 主表 → {T-###: 归一化状态}。"""
    path = os.path.join(ROOT, "docs", "dev", "TASKS.md")
    out = {}
    for l in read(path).split("\n"):
        m = re.match(r"^\|\s*(T-\d+)\s*\|", l)
        if not m:
            continue
        cells = [c.strip() for c in l.strip("|").split("|")]
        if len(cells) >= 6:
            st = cells[5].replace("*", "")
            st = re.sub(r"[（(].*?[）)]", "", st).split("·")[0].strip()
            out[m.group(1)] = st
    return out


def delivered_reqs():
    """ROADMAP 第四节索引表里状态含「已交付」的 REQ 编号集合。"""
    road = read(os.path.join(ROOT, "docs", "dev", "ROADMAP.md"))
    out = set()
    for l in road.split("\n"):
        m = re.match(r"^\|\s*REQ-(\d+)\s*\|.*已交付", l)
        if m:
            out.add(m.group(1))
    return out


# 所有可能含交叉引用的主文档（归档时同步改指针）
REF_DOCS = [
    "docs/dev/ROADMAP.md", "docs/dev/TASKS.md", "docs/DIRECTIVES.md",
    "docs/dev/WORKFLOW.md", "docs/test/TESTING.md", "docs/test/DELIVERY.md",
    "AI_WORK_GUIDE.md", "README.md", "docs/dev/ARCHITECTURE.md",
    "docs/dev/IMPLICIT-CONTRACTS.md", "docs/dev/PROCESS-CHECKLIST.md",
]


def sync_pointers(moves, dry=False):
    """moves: [(原相对路径, 新相对路径)]。把所有主文档+任务卡里的旧路径引用改成新路径。

    指针基准按各文档所在目录换算（相对链接）。只改路径式引用，不动纯编号提及。
    """
    # 收集所有要扫的文件：主文档 + 现存任务卡 + 归档任务卡
    targets = [os.path.join(ROOT, r) for r in REF_DOCS if os.path.isfile(os.path.join(ROOT, r))]
    targets += glob.glob(os.path.join(ROOT, "docs", "dev", "tasks", "T-*.md"))
    targets += glob.glob(os.path.join(ROOT, "docs", "archive", "tasks", "T-*.md"))
    changed = 0
    for tp in targets:
        if not os.path.isfile(tp):
            continue
        text = read(tp)
        orig = text
        base = os.path.dirname(tp)
        for old_rel, new_rel in moves:
            old_full = os.path.join(ROOT, old_rel)
            new_full = os.path.join(ROOT, new_rel)
            # 该文档里指向旧文件的相对链接
            old_link = os.path.relpath(old_full, base).replace("\\", "/")
            new_link = os.path.relpath(new_full, base).replace("\\", "/")
            if old_link != new_link:
                text = text.replace("(" + old_link + ")", "(" + new_link + ")")
        if text != orig:
            changed += 1
            if not dry:
                write(tp, text)
    return changed


def archive_requirements(dry=False):
    delivered = delivered_reqs()
    moves = []
    for f in sorted(glob.glob(os.path.join(ROOT, "docs", "dev", "requirements", "REQ-*.md"))):
        fn = os.path.basename(f)
        m = re.match(r"REQ-(\d+)", fn)
        if not m or m.group(1) not in delivered:
            continue
        old_rel = "docs/dev/requirements/" + fn
        new_rel = "docs/archive/requirements/" + fn
        moves.append((old_rel, new_rel))
        if not dry:
            os.makedirs(os.path.join(ROOT, "docs", "archive", "requirements"), exist_ok=True)
            shutil.move(f, os.path.join(ROOT, new_rel))
    n = sync_pointers(moves, dry)
    print(f"[requirements] 归档 {len(moves)} 份已交付需求单，同步 {n} 份文档指针")
    return moves


def archive_tasks(dry=False):
    status = task_status_map()
    cards = sorted(glob.glob(os.path.join(ROOT, "docs", "dev", "tasks", "T-*.md")),
                   key=lambda f: int(re.search(r"T-(\d+)", os.path.basename(f)).group(1)))
    # 保留编号最大的一张（供 R3 全量校验最近卡）
    keep = cards[-1] if cards else None
    moves = []
    for f in cards:
        fn = os.path.basename(f)
        tid = re.match(r"(T-\d+)", fn).group(1)
        if f == keep:
            continue
        if status.get(tid) != "已交付":
            continue
        old_rel = "docs/dev/tasks/" + fn
        new_rel = "docs/archive/tasks/" + fn
        moves.append((old_rel, new_rel))
        if not dry:
            os.makedirs(os.path.join(ROOT, "docs", "archive", "tasks"), exist_ok=True)
            shutil.move(f, os.path.join(ROOT, new_rel))
    n = sync_pointers(moves, dry)
    print(f"[tasks] 归档 {len(moves)} 张已交付历史卡（保留 {os.path.basename(keep) if keep else '无'}），同步 {n} 份文档指针")
    return moves


def archive_plans(dry=False):
    status = task_status_map()
    moves = []
    for f in sorted(glob.glob(os.path.join(ROOT, "docs", "dev", "PLAN-*.md"))):
        fn = os.path.basename(f)
        t = read(f)
        m = re.search(r"T-(\d+)", t[:150])
        tid = "T-" + m.group(1) if m else None
        if not tid or status.get(tid) != "已交付":
            continue
        old_rel = "docs/dev/" + fn
        new_rel = "docs/archive/plans/" + fn
        moves.append((old_rel, new_rel))
        if not dry:
            os.makedirs(os.path.join(ROOT, "docs", "archive", "plans"), exist_ok=True)
            shutil.move(f, os.path.join(ROOT, new_rel))
    n = sync_pointers(moves, dry)
    print(f"[plans] 归档 {len(moves)} 份已完成 PLAN，同步 {n} 份文档指针")
    return moves


def main():
    bad = _cliargs.reject_unknown(sys.argv, allow_flags=("--dry-run",),
                                 script_name="archive-docs.py", max_positional=1)
    if bad:
        return bad
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    dry = "--dry-run" in sys.argv
    if not args:
        print("用法：python tools/dev/archive-docs.py {requirements|tasks|plans|all} [--dry-run]")
        return 2
    cmd = args[0]
    if cmd == "requirements":
        archive_requirements(dry)
    elif cmd == "tasks":
        archive_tasks(dry)
    elif cmd == "plans":
        archive_plans(dry)
    elif cmd == "all":
        archive_requirements(dry)
        archive_tasks(dry)
        archive_plans(dry)
    else:
        print(f"未知子命令：{cmd}")
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
