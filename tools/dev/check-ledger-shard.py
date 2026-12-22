#!/usr/bin/env python3
"""台账分片门禁（D-120 / T-1002）：强制「主表保骨架 + 历史正文进归档分类目录 + 指针连接」。

用户要求（D-120）：台账历史正文迁归档、主表留索引、sp.py 聚合现算；
**后期所有 AI 必须按此标准执行，需要门禁，不要让内容散开。**
本脚本把该标准做成机械判据，挂 pre-commit + preflight + CI，违反即拒。

六条判据（全部静态可判，每条附负向验证思路）：
  S1 归档分类结构：docs/archive/ 下的归档文件必须在分类子目录
     （directives/tasks/delivery），不得平铺在 archive 根（README.md 除外）。
     负向：往 archive 根扔一个 D-999.md → 必红。
  S2 主表骨架完整：TASKS 任务行 9 列、DIRECTIVES 每条 ### D-xx 标题在、
     DELIVERY 功能行首列 ID。解析器依赖的列结构不许被分片破坏。
     负向：把某 TASKS 行砍成 5 列 → 必红。
  S3 长指令已分片：DIRECTIVES 主文件单条 ### D-xx 正文超阈值（600 字符）
     必须含归档指针（archive/directives/D-xx.md）。防止后期 AI 把长正文写回主文件。
     负向：往主文件塞一条 800 字符无指针的指令 → 必红。
  S4 指针可达：主表里所有 archive/ 指针必须指向真实存在的归档文件。
     负向：把指针改成不存在的 D-999 → 必红。
  S5 归档有回指：每个归档指令文件必须含「归档自」溯源说明（保证可追溯回主表）。
     负向：删掉归档文件的溯源行 → 必红。
  S6 归档分类命名：directives/ 下文件名必须 D-xx.md，tasks/ 下 T-###.md，
     delivery/ 下 <ID>.md。防止乱命名导致归类失效。
     负向：directives/ 下放 foo.md → 必红。

用法：python tools/dev/check-ledger-shard.py [项目根目录]
退出码：0 通过；1 有违规；2 环境/参数问题。
"""
import os
import re
import sys

import _cliargs

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# 长指令阈值：与 shard-ledger.py 一致（超过此字符数的主文件指令必须已分片）
DIRECTIVE_THRESHOLD = 600
# 归档分类子目录（一类一目录，不平铺）
ARCHIVE_CATEGORIES = {
    "directives": re.compile(r"^D-\d+\.md$"),
    "tasks": re.compile(r"^T-\d+\.md$"),
    "delivery": re.compile(r"^[A-Z]-?\d+[a-z]?\.md$"),
    "requirements": re.compile(r"^REQ-\d+-.*\.md$"),
    "plans": re.compile(r"^PLAN-D-\d+\.md$"),
}
ARCHIVE_ROOT_ALLOW = {"README.md"}


def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read()


def split_md_row(line):
    """按 Markdown 语义拆表格行（\\| 转义竖线，与 check-doc-facts 同口径）。"""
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


def fail(errors, msg):
    errors.append(msg)
    print(f"  ❌ {msg}")


def check_s1_archive_structure(root, errors):
    """S1：归档文件必须在分类子目录，不得平铺在 archive 根。"""
    print("[S1] 归档分类结构（一类一目录，不平铺）")
    arc = os.path.join(root, "docs", "archive")
    if not os.path.isdir(arc):
        print("  · 无 docs/archive/ 目录，跳过（尚未启用分片）")
        return
    flat = []
    for fn in os.listdir(arc):
        full = os.path.join(arc, fn)
        if os.path.isfile(full) and fn.endswith(".md") and fn not in ARCHIVE_ROOT_ALLOW:
            flat.append(fn)
    if flat:
        fail(errors, "S1 归档文件平铺在 archive 根（必须进分类子目录 directives/tasks/delivery）："
                     + "、".join(flat))
    else:
        print("  ✅ 归档根无平铺文件（README.md 除外）")
    # 子目录必须是已知分类
    for d in os.listdir(arc):
        full = os.path.join(arc, d)
        if os.path.isdir(full) and d not in ARCHIVE_CATEGORIES:
            fail(errors, f"S1 未知归档分类目录 docs/archive/{d}/"
                         f"（合法分类：{', '.join(ARCHIVE_CATEGORIES)}；新增类别须登记）")


def check_s2_skeleton(root, errors):
    """S2：主表骨架完整（解析器依赖的列结构）。"""
    print("[S2] 主表骨架完整（9 列任务行 / D-xx 标题 / DELIVERY ID）")
    tasks = os.path.join(root, "docs", "dev", "TASKS.md")
    if os.path.isfile(tasks):
        bad = 0
        n = 0
        for ln, line in enumerate(read(tasks).split("\n"), 1):
            if not line.startswith("| T-"):
                continue
            n += 1
            cells = split_md_row(line)
            if len(cells) != 9:
                fail(errors, f"S2 TASKS.md:{ln} 任务行 {len(cells)} 列 ≠ 9（分片不得改列结构）")
                bad += 1
        if bad == 0:
            print(f"  ✅ TASKS {n} 条任务行均为 9 列骨架")
    directives = os.path.join(root, "docs", "DIRECTIVES.md")
    if os.path.isfile(directives):
        d_ids = re.findall(r"^###\s+(D-\d+)", read(directives), re.M)
        if not d_ids:
            fail(errors, "S2 DIRECTIVES.md 无 ### D-xx 标题（骨架被破坏）")
        else:
            print(f"  ✅ DIRECTIVES {len(d_ids)} 条 D-xx 标题在")
    delivery = os.path.join(root, "docs", "test", "DELIVERY.md")
    if os.path.isfile(delivery):
        ids = re.findall(r"^\|\s*([A-Z]-?\d+[a-z]?)\s*\|", read(delivery), re.M)
        if not ids:
            fail(errors, "S2 DELIVERY.md 无功能行首列 ID（骨架被破坏）")
        else:
            print(f"  ✅ DELIVERY {len(ids)} 个功能行 ID 在")


def check_s3_long_directive_sharded(root, errors):
    """S3：主文件长指令必须含归档指针（防止长正文回流主表）。"""
    print("[S3] 长指令已分片（超阈值必带归档指针）")
    path = os.path.join(root, "docs", "DIRECTIVES.md")
    if not os.path.isfile(path):
        return
    text = read(path)
    blocks = re.split(r"(?=^###\s+D-\d+)", text, flags=re.M)
    bad = []
    checked = 0
    for blk in blocks:
        m = re.match(r"^###\s+(D-\d+)", blk, re.M)
        if not m:
            continue
        did = m.group(1)
        # 只校验「指令记录块」（含三项表格的），跳过第三节现行速查里的 ### 3.x
        if "| 原始指令 |" not in blk and "| 结论与约束 |" not in blk:
            continue
        checked += 1
        if len(blk) > DIRECTIVE_THRESHOLD:
            if f"archive/directives/{did}.md" not in blk:
                bad.append(f"{did}（{len(blk)} 字符 > {DIRECTIVE_THRESHOLD}，无归档指针）")
    if bad:
        fail(errors, "S3 主文件长指令未分片（历史正文必须迁归档，主表留摘要+指针）："
                     + "、".join(bad))
    else:
        print(f"  ✅ {checked} 条指令记录块，长指令均带归档指针")


def check_s4_pointer_reachable(root, errors):
    """S4：主表归档指针必须可达。"""
    print("[S4] 归档指针可达")
    bad = []
    n = 0
    for rel in ("docs/DIRECTIVES.md", "docs/dev/TASKS.md", "docs/test/DELIVERY.md"):
        path = os.path.join(root, rel)
        if not os.path.isfile(path):
            continue
        base = os.path.dirname(path)
        for m in re.finditer(r"\]\((archive/[^)]+\.md)\)", read(path)):
            n += 1
            target = m.group(1).split("#")[0]
            full = os.path.normpath(os.path.join(base, target))
            if not os.path.exists(full):
                bad.append(f"{rel} → {target}")
    if bad:
        fail(errors, "S4 归档指针指向不存在的文件：" + "、".join(bad))
    else:
        print(f"  ✅ {n} 处归档指针全部可达")


def check_s5_archive_backref(root, errors):
    """S5：归档指令文件必须含溯源说明（可追溯回主表）。"""
    print("[S5] 归档溯源回指")
    arc = os.path.join(root, "docs", "archive", "directives")
    if not os.path.isdir(arc):
        print("  · 无归档指令目录，跳过")
        return
    bad = []
    n = 0
    for fn in sorted(os.listdir(arc)):
        if not fn.endswith(".md"):
            continue
        n += 1
        if "归档自" not in read(os.path.join(arc, fn)):
            bad.append(fn)
    if bad:
        fail(errors, "S5 归档文件缺溯源说明（须含「归档自」指明来源台账）：" + "、".join(bad))
    else:
        print(f"  ✅ {n} 个归档指令文件均含溯源回指")


def check_s6_archive_naming(root, errors):
    """S6：归档分类目录内文件命名规范。"""
    print("[S6] 归档分类命名")
    arc = os.path.join(root, "docs", "archive")
    if not os.path.isdir(arc):
        return
    bad = []
    for cat, pat in ARCHIVE_CATEGORIES.items():
        d = os.path.join(arc, cat)
        if not os.path.isdir(d):
            continue
        for fn in os.listdir(d):
            if fn.endswith(".md") and not pat.match(fn):
                bad.append(f"{cat}/{fn}")
    if bad:
        fail(errors, "S6 归档文件命名不规范（directives=D-xx.md / tasks=T-###.md / delivery=<ID>.md）："
                     + "、".join(bad))
    else:
        print("  ✅ 归档分类命名规范")


def check_s7_selftest_isolation(root, errors):
    """S7（D-120/T-1003）：selftest 物理隔离——产品 exe 源清单不含 selftest.cpp，
    独立 deskmate-selftest 目标存在。防止后期 AI 把测试代码塞回产品 exe。"""
    print("[S7] selftest 物理隔离（产品 exe 不含测试代码）")
    cmake = os.path.join(root, "CMakeLists.txt")
    if not os.path.isfile(cmake):
        fail(errors, "S7 缺 CMakeLists.txt，无法校验 selftest 隔离")
        return
    text = read(cmake)
    # 产品源清单 DESKMATE_APP_SOURCES 块内不得含 selftest.cpp
    m = re.search(r"set\(DESKMATE_APP_SOURCES(.*?)\)", text, re.S)
    if m and "selftest.cpp" in m.group(1):
        fail(errors, "S7 产品 DESKMATE_APP_SOURCES 含 selftest.cpp（测试代码必须隔离到 deskmate-selftest）")
    else:
        print("  ✅ 产品 exe 源清单不含 selftest.cpp")
    # 独立自测目标存在
    if "add_executable(deskmate-selftest" not in text:
        fail(errors, "S7 缺独立 deskmate-selftest 目标（selftest 必须独立成 exe）")
    else:
        print("  ✅ 独立 deskmate-selftest 目标存在")
    # 产品 main.cpp 不得含 runSelfTest 调用
    main = os.path.join(root, "app", "main.cpp")
    if os.path.isfile(main) and "runSelfTest" in read(main):
        fail(errors, "S7 产品 main.cpp 含 runSelfTest 调用（自测入口必须在独立 exe）")
    else:
        print("  ✅ 产品 main.cpp 无自测入口")


def _task_status_map(root):
    """TASKS 主表 → {T-###: 归一化状态}（与 archive-docs.py 同口径）。"""
    path = os.path.join(root, "docs", "dev", "TASKS.md")
    out = {}
    if not os.path.isfile(path):
        return out
    for l in read(path).split("\n"):
        m = re.match(r"^\|\s*(T-\d+)\s*\|", l)
        if not m:
            continue
        cells = split_md_row(l)
        if len(cells) >= 6:
            st = cells[5].replace("*", "")
            st = re.sub(r"[（(].*?[）)]", "", st).split("·")[0].strip()
            out[m.group(1)] = st
    return out


def check_s9_tasks_indexed(root, errors):
    """S9（D-120/T-1005）：TASKS 验收列索引化——不得留长叙述（>100 字且无指针），
    完整验收必须在任务卡/归档，主表只留摘要+指针。后期 AI 按此维护，串行区改一行索引。"""
    print("[S9] TASKS 验收列索引化（长叙述迁卡/归档，主表留摘要+指针）")
    path = os.path.join(root, "docs", "dev", "TASKS.md")
    if not os.path.isfile(path):
        return
    bad = []
    for ln, line in enumerate(read(path).split("\n"), 1):
        if not line.startswith("| T-"):
            continue
        cells = split_md_row(line)
        if len(cells) != 9:
            continue
        acc = cells[6]
        has_ptr = "详见任务卡" in acc or "详见归档" in acc
        if len(acc) > 100 and not has_ptr:
            bad.append(f"{cells[0]}（验收列 {len(acc)} 字无指针）")
    if bad:
        fail(errors, "S9 TASKS 验收列留长叙述未索引化（完整验收迁卡/归档，主表留摘要+指针）："
                     + "、".join(bad[:8]))
    else:
        print("  ✅ TASKS 验收列均索引化（无长叙述滞留主表）")


def check_s10_conversation_units(root, errors):
    """S10（D-124/T-1014）：ConversationExtension 热点拆分——conversation 目录下
    每个 .cpp/.h 单元 ≤1000 行（用户拍板门槛），防上帝对象回潮。后期 AI 新增逻辑
    应放进对应单元或新建单元，不得把门面堆回千行以上。"""
    print("[S10] conversation 单元行数 ≤1000（防上帝对象回潮）")
    d = os.path.join(root, "features", "conversation")
    if not os.path.isdir(d):
        return
    bad = []
    for fn in sorted(os.listdir(d)):
        if not fn.endswith((".cpp", ".h")):
            continue
        n = len(read(os.path.join(d, fn)).split("\n"))
        if n > 1000:
            bad.append(f"{fn}（{n} 行）")
    if bad:
        fail(errors, "S10 conversation 单元超 1000 行（拆单元，勿堆门面）：" + "、".join(bad))
    else:
        print("  ✅ conversation 各单元均 ≤1000 行")


def check_s8_completed_archived(root, errors):
    """S8（D-120/T-1004）：完成即归档——已交付需求单/历史任务卡/完成 PLAN 必须在归档，
    未完成的留外头。后期 AI 按此规则维护，索引留指针、内容不进上下文。"""
    print("[S8] 完成即归档（已交付需求单/历史卡/完成 PLAN 进归档，未完成留外）")
    status = _task_status_map(root)
    bad = []

    # ① requirements/ 不得留已交付需求单
    road = os.path.join(root, "docs", "dev", "ROADMAP.md")
    delivered_reqs = set()
    if os.path.isfile(road):
        for l in read(road).split("\n"):
            m = re.match(r"^\|\s*REQ-(\d+)\s*\|.*已交付", l)
            if m:
                delivered_reqs.add(m.group(1))
    req_dir = os.path.join(root, "docs", "dev", "requirements")
    if os.path.isdir(req_dir):
        for fn in os.listdir(req_dir):
            m = re.match(r"REQ-(\d+)", fn)
            if m and m.group(1) in delivered_reqs:
                bad.append(f"requirements/{fn} 已交付却未归档")

    # ② tasks/ 已交付历史卡最多保留 1 张（最近，供 R3）
    tasks_dir = os.path.join(root, "docs", "dev", "tasks")
    if os.path.isdir(tasks_dir):
        delivered_cards = []
        for fn in os.listdir(tasks_dir):
            m = re.match(r"(T-\d+)\.md$", fn)
            if m and status.get(m.group(1)) == "已交付":
                delivered_cards.append(fn)
        if len(delivered_cards) > 1:
            bad.append(f"tasks/ 留了 {len(delivered_cards)} 张已交付历史卡（最多保留 1 张最近卡供 R3，其余应归档）")

    # ③ dev/ 不得留对应任务已交付的 PLAN
    dev_dir = os.path.join(root, "docs", "dev")
    if os.path.isdir(dev_dir):
        for fn in os.listdir(dev_dir):
            if not re.match(r"PLAN-D-\d+\.md$", fn):
                continue
            t = read(os.path.join(dev_dir, fn))
            m = re.search(r"T-(\d+)", t[:150])
            if m and status.get("T-" + m.group(1)) == "已交付":
                bad.append(f"dev/{fn} 对应任务已交付却未归档")

    if bad:
        fail(errors, "S8 完成未归档（已交付内容必须进 docs/archive/ 分类目录，索引留指针）：\n     "
                     + "\n     ".join(bad))
    else:
        print("  ✅ 已交付需求单/历史卡/完成 PLAN 均已归档，未完成留外")


def main():
    bad = _cliargs.reject_unknown(sys.argv, script_name="check-ledger-shard.py")
    if bad:
        return bad
    root = os.path.normpath(sys.argv[1] if len(sys.argv) > 1 else ROOT)
    print(f"台账分片门禁（D-120/T-1002/T-1003/T-1004）  项目根：{root}\n")
    errors = []
    check_s1_archive_structure(root, errors)
    check_s2_skeleton(root, errors)
    check_s3_long_directive_sharded(root, errors)
    check_s4_pointer_reachable(root, errors)
    check_s5_archive_backref(root, errors)
    check_s6_archive_naming(root, errors)
    check_s7_selftest_isolation(root, errors)
    check_s8_completed_archived(root, errors)
    check_s9_tasks_indexed(root, errors)
    check_s10_conversation_units(root, errors)
    print()
    if errors:
        print(f"❌ 台账分片/测试隔离/归档/索引化标准未满足（{len(errors)} 项）——历史正文进归档分类目录、主表保骨架+指针、测试代码隔离、完成即归档、验收索引化，不得散开：")
        for e in errors:
            print(f"   - {e}")
        return 1
    print("✅ 台账分片门禁通过：归档分类不平铺 / 主表骨架完整 / 长指令已分片 / 指针可达 / 溯源回指 / 命名规范 / selftest 隔离 / 完成即归档 / 验收索引化")
    return 0


if __name__ == "__main__":
    sys.exit(main())
