#!/usr/bin/env python3
"""台账分片迁移工具（D-120 / T-1002，一次性基建脚本）。

把主台账里「追溯时才需要」的历史正文迁到 docs/archive/ 与任务卡，
主表保留门禁解析器依赖的列骨架 + 短摘要 + 指针。

设计原则（用户拍板「保骨架搬正文」）：
  · 现有解析器（sp.py / check-doc-facts / check-doc-sync / gen-html-docs）
    按固定列位读主表，本工具**不改列结构、不删行**，只压缩单元格正文。
  · 短条目（已是结论摘要）不动；长条目才搬，避免为短内容增加指针开销。
  · 归档入库可追溯，门禁豁免（同 tasks/ 逻辑）。

子命令：
  directives   迁移 DIRECTIVES 长指令落地过程到 docs/archive/directives/
  tasks        迁移 TASKS 验收标准列长叙述到任务卡（无卡则建归档）
  delivery     迁移 DELIVERY 长验证细节到归档（按需）
  --dry-run    只打印会搬什么，不写文件

退出码：0 成功；1 有错误；2 环境/参数问题。
"""
import io
import os
import re
import sys

import _cliargs

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ARCHIVE = os.path.join(ROOT, "docs", "archive")

# 长条目阈值：超过此字符数才搬（短条目本身已是摘要，搬走反增指针开销）
DIRECTIVE_THRESHOLD = 600
# T-1005 索引化：验收列 >40 字即压缩为「摘要+指针」，完整叙述迁卡/归档（主表只留索引）
TASK_ACCEPT_THRESHOLD = 40


def read(path):
    with io.open(path, "r", encoding="utf-8") as f:
        return f.read()


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with io.open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def split_md_row(line):
    """按 Markdown 语义拆表格行（\\| 是转义竖线，与 check-doc-facts 同口径）。"""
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


def first_sentence(text, limit=120):
    """取结论首句作摘要（按中文句号/分号切，去 markdown 强调）。"""
    t = text.replace("**", "").replace("`", "").strip()
    t = re.sub(r"\s+", " ", t)
    for sep in ("。", "；", "; "):
        if sep in t:
            t = t.split(sep, 1)[0]
            break
    if len(t) > limit:
        t = t[:limit] + "…"
    return t


def shard_directives(dry=False):
    path = os.path.join(ROOT, "docs", "DIRECTIVES.md")
    text = read(path)
    # 按 ### D-xx 切块（保留分隔符）
    blocks = re.split(r"(?=^###\s+D-\d+)", text, flags=re.M)
    moved, kept = [], []
    out = []
    for blk in blocks:
        m = re.match(r"^###\s+(D-\d+)\s+(.*)$", blk, re.M)
        if not m:
            out.append(blk)
            continue
        did, title = m.group(1), m.group(2).strip()
        # 短指令（已是结论摘要）保留全文；长指令一律分片（含活跃指令，标准统一无例外）
        if len(blk) <= DIRECTIVE_THRESHOLD:
            kept.append(did)
            out.append(blk)
            continue
        # 已分片的（含归档指针）跳过，避免重复迁移
        if f"archive/directives/{did}.md" in blk:
            kept.append(did)
            out.append(blk)
            continue
        # 解析三行表格
        rows = {}
        for line in blk.split("\n"):
            if line.strip().startswith("|"):
                cells = split_md_row(line)
                if len(cells) >= 2 and cells[0] in ("原始指令", "结论与约束", "关联"):
                    rows[cells[0]] = cells[1]
        conclusion = rows.get("结论与约束", "")
        summary = first_sentence(conclusion)
        # 归档完整正文
        arc_rel = f"docs/archive/directives/{did}.md"
        arc_body = (f"# {did} {title}\n\n"
                    f"> 归档自 `docs/DIRECTIVES.md`（D-120/T-1002 分片）。"
                    f"主台账留结论摘要+指针，完整落地过程在此。\n\n"
                    + blk.split("\n", 1)[1].lstrip("\n"))
        if not dry:
            write(os.path.join(ROOT, arc_rel), arc_body)
        # 主文件替换为摘要+指针（保留标题行与关联）
        link = f"archive/directives/{did}.md"
        new_blk = (f"### {did} {title}\n\n"
                   f"> 结论：{summary}\n"
                   f"> 完整落地过程见 [{did} 归档]({link})。\n")
        if "关联" in rows:
            new_blk += f"\n关联：{rows['关联']}\n"
        new_blk += "\n"
        out.append(new_blk)
        moved.append((did, len(blk), len(new_blk)))
    if not dry:
        write(path, "".join(out))
    print(f"[directives] 迁移 {len(moved)} 条长指令到归档，保留 {len(kept)} 条短/活跃指令")
    for did, old, new in moved[:8]:
        print(f"  {did}: {old} → {new} 字符")
    if len(moved) > 8:
        print(f"  …共 {len(moved)} 条")
    saved = sum(o - n for _, o, n in moved)
    print(f"  主文件预计省 {saved} 字符（{saved*100//max(1,len(text))}%）")
    return 0


def shard_tasks(dry=False):
    """TASKS 验收标准列长叙述迁任务卡/归档，主表留短摘要+指针。

    保骨架：9 列结构不变、212 行不变、状态/来源/依赖列不动（解析器依赖）。
    只压缩第 7 列（验收标准，idx6）：超阈值的长叙述迁出，留摘要+「详见任务卡」指针。
    有任务卡的补进任务卡「## 验收标准」节；无卡的早期任务建 docs/archive/tasks/T-###.md。
    """
    path = os.path.join(ROOT, "docs", "dev", "TASKS.md")
    text = read(path)
    lines = text.split("\n")
    moved, kept = [], []
    out = []
    for line in lines:
        if not line.startswith("| T-"):
            out.append(line)
            continue
        cells = split_md_row(line)
        if len(cells) != 9:
            out.append(line)
            continue
        tid = cells[0]
        accept = cells[6]
        # 已分片的（含「详见任务卡」指针）跳过
        if "详见任务卡" in accept or "详见归档" in accept:
            kept.append(tid)
            out.append(line)
            continue
        if len(accept) <= TASK_ACCEPT_THRESHOLD:
            kept.append(tid)
            out.append(line)
            continue
        # 摘要：取验收首句（索引化后主表只留 ≤40 字摘要+指针）
        summary = first_sentence(accept, limit=40)
        card = os.path.join(ROOT, "docs", "dev", "tasks", tid + ".md")
        arc_card = os.path.join(ROOT, "docs", "archive", "tasks", tid + ".md")
        arc_rel = f"docs/archive/tasks/{tid}.md"
        if os.path.isfile(card):
            # 有活跃任务卡：完整验收补进卡
            pointer = f"详见任务卡 [{tid}](tasks/{tid}.md)"
            if not dry:
                _append_acceptance_to_card(card, tid, accept)
            target = pointer
        elif os.path.isfile(arc_card):
            # 卡已归档：完整验收补进归档卡，指针指向归档
            pointer = f"详见任务卡 [{tid}](../archive/tasks/{tid}.md)"
            if not dry:
                _append_acceptance_to_card(arc_card, tid, accept)
            target = pointer
        else:
            # 无卡：建归档
            pointer = f"详见归档 [{tid}](../archive/tasks/{tid}.md)"
            arc_body = (f"# {tid} 验收标准（归档）\n\n"
                        f"> 归档自 `docs/dev/TASKS.md`（D-120/T-1002 分片）。"
                        f"主表留摘要+指针，完整验收叙述在此。\n\n"
                        f"{accept}\n")
            if not dry:
                write(os.path.join(ROOT, arc_rel), arc_body)
            target = pointer
        cells[6] = f"{summary}（{target}）"
        new_line = "| " + " | ".join(cells) + " |"
        out.append(new_line)
        moved.append((tid, len(accept), len(cells[6])))
    if not dry:
        write(path, "\n".join(out))
    print(f"[tasks] 迁移 {len(moved)} 条长验收叙述，保留 {len(kept)} 条短/已分片")
    for tid, old, new in moved[:6]:
        print(f"  {tid}: 验收列 {old} → {new} 字符")
    if len(moved) > 6:
        print(f"  …共 {len(moved)} 条")
    saved = sum(o - n for _, o, n in moved)
    print(f"  主文件预计省 {saved} 字符（{saved*100//max(1,len(text))}%）")
    return 0


def _append_acceptance_to_card(card, tid, accept):
    """把完整验收叙述补进任务卡（追加「## 验收标准（完整）」节，幂等）。"""
    text = read(card)
    marker = "## 验收标准（完整·归档自 TASKS）"
    if marker in text:
        return  # 已补过，幂等
    section = (f"\n\n{marker}\n\n"
               f"> 本节由 D-120/T-1002 从 TASKS.md 验收标准列迁入（完整叙述）。"
               f"主表留摘要+指针。\n\n{accept}\n")
    write(card, text.rstrip() + section)


DELIVERY_CELL_THRESHOLD = 300


def shard_delivery(dry=False):
    """DELIVERY 长验证/实现细节迁归档，主表保首列 ID + 末列状态 + 摘要+指针。

    DELIVERY 列数异构（4/5/6 列），按「单元格内容长度」压缩：中间列（非首列 ID、
    非末列状态）超阈值的长叙述迁 docs/archive/delivery/<ID>.md，留摘要+指针。
    首列 ID 与末列状态不动（fact_delivery 按末列统计 ✅/🤖，check-doc-sync 按首列识别）。
    """
    path = os.path.join(ROOT, "docs", "test", "DELIVERY.md")
    text = read(path)
    start = text.find("## 一、P0 功能清单")
    end = text.find("## 二·五")
    if start < 0 or end <= start:
        print("[delivery] 未找到功能清单区间，跳过")
        return 0
    head, seg, tail = text[:start], text[start:end], text[end:]
    out = []
    moved = []
    for line in seg.split("\n"):
        m = re.match(r"^\|\s*([A-Z]-?\d+[a-z]?)\s*\|", line)
        if not m:
            out.append(line)
            continue
        fid = m.group(1)
        cells = split_md_row(line)
        if len(cells) < 4:
            out.append(line)
            continue
        # 中间列 = idx 1..len-2（保首列 ID idx0、末列状态 idx-1）
        long_cells = []
        for i in range(1, len(cells) - 1):
            if len(cells[i]) > DELIVERY_CELL_THRESHOLD and "详见归档" not in cells[i]:
                long_cells.append((i, cells[i]))
        if not long_cells:
            out.append(line)
            continue
        # 归档完整行（所有中间列原文）
        arc_rel = f"docs/archive/delivery/{fid}.md"
        arc_body = (f"# {fid} 实现与验证细节（归档）\n\n"
                    f"> 归档自 `docs/test/DELIVERY.md`（D-120/T-1002 分片）。"
                    f"主表保 ID+状态+摘要+指针，完整细节在此。\n\n")
        for i, content in long_cells:
            arc_body += f"## 列 {i+1}\n\n{content}\n\n"
        if not dry:
            write(os.path.join(ROOT, arc_rel), arc_body)
        # 主表中间列压缩为摘要+指针（只压第一个长列，其余长列也压但共用指针）
        for i, content in long_cells:
            summary = first_sentence(content, limit=60)
            cells[i] = f"{summary}（详见归档 [{fid}](../archive/delivery/{fid}.md)）"
        out.append("| " + " | ".join(cells) + " |")
        moved.append(fid)
    if not dry:
        write(path, head + "\n".join(out) + tail)
    print(f"[delivery] 迁移 {len(moved)} 条长细节到归档")
    print(f"  示例：{', '.join(moved[:8])}")
    return 0


def main():
    bad = _cliargs.reject_unknown(sys.argv, allow_flags=("--dry-run",),
                                 script_name="shard-ledger.py", max_positional=1)
    if bad:
        return bad
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    dry = "--dry-run" in sys.argv
    if not args:
        print("用法：python tools/dev/shard-ledger.py {directives|tasks|delivery} [--dry-run]")
        return 2
    cmd = args[0]
    if cmd == "directives":
        return shard_directives(dry)
    if cmd == "tasks":
        return shard_tasks(dry)
    if cmd == "delivery":
        return shard_delivery(dry)
    print(f"未知子命令：{cmd}")
    return 2


if __name__ == "__main__":
    sys.exit(main())
