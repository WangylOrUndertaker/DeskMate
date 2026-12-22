#!/usr/bin/env python3
"""任务交付状态自动回写（D-120 / T-1005，流程优化：减少回写触碰面）。

痛点（用户）：任务交付时要手工改 TASKS 状态 + GUIDE/README 任务数与交付数 + 统计表，
4 处易漏。本脚本一条命令现算并回写所有数字声明，与 check-doc-facts 同口径，
改完即过门禁。后期 AI 交付任务统一用它，不再手工抄数字。

子命令：
  sync              现算 TASKS 状态分布 + DELIVERY 计数，回写 GUIDE/README/TASKS 统计表。
  deliver T-###     把指定任务状态改为「已交付」，再 sync。
  --dry-run         只打印会改什么，不写文件。

回写目标（与 check-doc-facts 校验点一一对应）：
  · AI_WORK_GUIDE「| 任务表 | N 个任务：... 已交付 / ...」整行状态分布
  · AI_WORK_GUIDE「| 交付清单 | N 项功能条目：M 项完全自动化通过；K 项标注 🤖」
  · README「| 交付项 | N 项功能条目：M 项完全自动化通过；K 项 🤖」
  · TASKS「| 任务总数 | N |」

退出码：0 成功；1 有错误；2 环境/参数问题。
"""
import io
import os
import re
import sys

import _cliargs

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def read(path):
    with io.open(path, "r", encoding="utf-8") as f:
        return f.read()


def write(path, text):
    with io.open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def split_md_row(line):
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


def norm_status(raw):
    st = raw.replace("*", "")
    st = re.sub(r"[（(].*?[）)]", "", st).split("·")[0].strip()
    return st


def task_distribution():
    """现算 TASKS 任务总数 + 状态分布（与 check-doc-facts.fact_tasks 同口径）。"""
    path = os.path.join(ROOT, "docs", "dev", "TASKS.md")
    rows = []
    for l in read(path).split("\n"):
        if re.match(r"^\|\s*T-\d+\s*\|", l):
            rows.append(split_md_row(l))
    dist = {}
    for c in rows:
        st = norm_status(c[5]) if len(c) > 5 else ""
        if st:
            dist[st] = dist.get(st, 0) + 1
    return len(rows), dist


def delivery_counts():
    """现算 DELIVERY 功能表行数 + 纯 ✅ + 🤖（与 check-doc-facts.fact_delivery 同口径）。"""
    text = read(os.path.join(ROOT, "docs", "test", "DELIVERY.md"))
    start = text.find("## 一、P0 功能清单")
    end = text.find("## 二·五")
    seg = text[start:end] if start >= 0 and end > start else text
    rows = []
    for l in seg.split("\n"):
        l = l.strip()
        if not l.startswith("|"):
            continue
        c = split_md_row(l)
        if c and re.match(r"^[A-J]\d+[a-z]?$", c[0].replace("~~", "").strip()):
            rows.append(c)
    pure_ok = sum(1 for c in rows if "✅" in c[-1] and "🤖" not in c[-1])
    em = sum(1 for c in rows if "🤖" in c[-1])
    return len(rows), pure_ok, em


# 状态分布输出顺序（与 sp.py status 一致）
ORDER = ("已交付", "待验证", "开发中", "排期", "提出", "已评审", "待确认",
         "方案待评估", "搁置", "已撤销")


def sync(dry=False):
    n, dist = task_distribution()
    total, ok_n, em_n = delivery_counts()
    changes = []

    # ① GUIDE 任务表行
    guide = os.path.join(ROOT, "AI_WORK_GUIDE.md")
    text = read(guide)
    parts = ["%d %s" % (dist[s], s) for s in ORDER if dist.get(s)]
    extra = [s for s in dist if s not in ORDER and dist[s]]
    parts += ["%d %s" % (dist[s], s) for s in extra]
    new_task_line = ("| 任务表 | **%d 个任务：%s**（明细以 `sp.py status` 现算为准） |"
                     % (n, " / ".join(parts)))
    text2 = re.sub(r"^\| 任务表 \|.*$", new_task_line, text, count=1, flags=re.M)
    if text2 != text:
        changes.append("GUIDE 任务表行")
        text = text2
    # ② GUIDE 交付清单行
    new_del_line = ("| 交付清单 | **%d 项功能条目：%d 项完全自动化通过；%d 项标注 🤖**"
                    "（需真实鼠标注入、飞书真实查询或搜索 Key），待沙箱外执行 |"
                    % (total, ok_n, em_n))
    text2 = re.sub(r"^\| 交付清单 \|.*$", new_del_line, text, count=1, flags=re.M)
    if text2 != text:
        changes.append("GUIDE 交付清单行")
        text = text2
    if not dry:
        write(guide, text)

    # ③ README 交付项行
    readme = os.path.join(ROOT, "README.md")
    rt = read(readme)
    new_rd = ("| 交付项 | %d 项功能条目：%d 项完全自动化通过；%d 项 🤖 待沙箱外执行"
              "（见 [交付清单](docs/test/DELIVERY.md)） |" % (total, ok_n, em_n))
    rt2 = re.sub(r"^\| 交付项 \|.*$", new_rd, rt, count=1, flags=re.M)
    if rt2 != rt:
        changes.append("README 交付项行")
        if not dry:
            write(readme, rt2)

    # ④ TASKS 统计表任务总数
    tasks = os.path.join(ROOT, "docs", "dev", "TASKS.md")
    tt = read(tasks)
    tt2 = re.sub(r"^\| 任务总数 \| \d+ \|$", "| 任务总数 | %d |" % n, tt, count=1, flags=re.M)
    if tt2 != tt:
        changes.append("TASKS 统计表任务总数")
        if not dry:
            write(tasks, tt2)

    print("[sync] 任务 %d（已交付 %d）/ 交付 %d 项（✅ %d / 🤖 %d）"
          % (n, dist.get("已交付", 0), total, ok_n, em_n))
    print("  回写：%s" % ("、".join(changes) if changes else "无变化（已一致）"))
    return 0


def deliver(tid, dry=False):
    path = os.path.join(ROOT, "docs", "dev", "TASKS.md")
    lines = read(path).split("\n")
    found = False
    for i, l in enumerate(lines):
        m = re.match(r"^\|\s*(T-\d+)\s*\|", l)
        if m and m.group(1) == tid:
            cells = split_md_row(l)
            if len(cells) != 9:
                print(f"❌ {tid} 行列数异常（{len(cells)}），无法改状态")
                return 1
            cells[5] = "已交付"
            lines[i] = "| " + " | ".join(cells) + " |"
            found = True
            break
    if not found:
        print(f"❌ 未找到任务 {tid}")
        return 1
    if not dry:
        write(path, "\n".join(lines))
    print(f"[deliver] {tid} 状态 → 已交付")
    return sync(dry)


def main():
    bad = _cliargs.reject_unknown(sys.argv, allow_flags=("--dry-run",),
                                 script_name="deliver-task.py", max_positional=2)
    if bad:
        return bad
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    dry = "--dry-run" in sys.argv
    if not args:
        print("用法：python tools/dev/deliver-task.py {sync|deliver T-###} [--dry-run]")
        return 2
    if args[0] == "sync":
        return sync(dry)
    if args[0] == "deliver":
        if len(args) < 2 or not re.match(r"^T-\d+$", args[1]):
            print("用法：python tools/dev/deliver-task.py deliver T-###")
            return 2
        return deliver(args[1], dry)
    print(f"未知子命令：{args[0]}")
    return 2


if __name__ == "__main__":
    sys.exit(main())
