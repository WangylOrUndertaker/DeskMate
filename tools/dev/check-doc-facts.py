#!/usr/bin/env python3
"""文档事实校验：防止"散文里的数字"与代码/台账实况脱节（铁律 17 + 铁律 18）。

检查五类事实：
  1. 任务数 —— TASKS.md 实际任务行数、各状态计数，必须与 README / 总纲 的声明一致。
  2. 代码规模 —— 仓库实际 .h/.cpp 文件数，必须与总纲"规模参考"的声明一致。
  3. 交付条目 —— DELIVERY.md 功能表实际行数与 ✅/🤖 计数，必须与 README / 总纲一致。
  4. 右键菜单 —— PetMenu.qml 的实际菜单项，必须与 TESTING.md T2 步骤文案一致。
  5. 台账叙述 —— TASKS 描述列 / DIRECTIVES 落地行 / REQ 验收表里，禁止残留已订正的错误数字（T-228）。
  另附：阅读文档项数 —— README 若声明"共 N 项"，必须等于 AI_WORK_GUIDE 阅读顺序行数
       （**不声明不罚**，避免 README 平白多一个要跟着改的副本，T-245）。

为什么需要这个脚本（D-27 根因）：
  这些数字以前靠"抄上一版加一行"维护，没有任何执行点。T-225 的验收标准里
  写了"脚本解析 DELIVERY 功能行"，实际并未实现，于是 58/49 这两个数字
  自写进文档起就与实际行数不符。同一失败模式在 D-15 已记录过一次——
  靠人眼维护的数字，改的当下是对的，下一轮必错。

口径（用户 2026-12-11 拍板）：
  交付条目按 DELIVERY 功能表的**实际数据行**统计，含已划掉的 C4（勿扰模式，
  已按用户要求移除，但表格保留其行以说明"移除"这一事实）。不写"跳过划掉行"
  之类特例，规则单一只按行数，避免统计口径本身出错。

用法：python tools/dev/check-doc-facts.py [项目根目录]
退出码：0 = 一致；1 = 有不一致；2 = 文件缺失等无法校验的情况。
"""
import os
import re
import sys

# 同目录工具：未知参数直接报错，不再静默当路径用（T-266 / D-48）
import _cliargs

# ---------- 通用读取与解析 ----------

def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def fail(errors, msg):
    errors.append(msg)
    print(f"  ❌ {msg}")


def ok(msg):
    print(f"  ✅ {msg}")


def parse_table_rows(text, id_re):
    """从 Markdown 表格行中取出首列匹配 id_re 的行，返回 [列列表]。

    注意：首列可能是删除线形式 `~~C4~~`（表示该项已移除但保留记录），
    必须先去掉 `~~` 再匹配，否则会静默漏掉整行——本脚本初版就因此
    把 58 行算成 57 行，反而"证明"了文档写错。
    """
    rows = []
    for line in text.split("\n"):
        line = line.strip()
        if not line.startswith("|"):
            continue
        cells = [c.strip() for c in line.strip("|").split("|")]
        if not cells:
            continue
        first = cells[0].replace("~~", "").strip()
        if re.match(id_re, first):
            rows.append(cells)
    return rows


# ---------- 事实源采集 ----------

def fact_tasks(root):
    """TASKS.md 任务行数 + 状态分布。状态列 = 第 6 列（idx 5）。"""
    path = os.path.join(root, "docs", "dev", "TASKS.md")
    rows = parse_table_rows(read(path), r"^T-\d+$")
    dist = {}
    for c in rows:
        status = c[5] if len(c) > 5 else ""
        dist[status] = dist.get(status, 0) + 1
    return len(rows), dist


def fact_cpp_files(root):
    """仓库实际 .h/.cpp 文件数（排除构建目录与 tools/，与总纲"规模参考"口径一致）。"""
    dirs = ["app", "core", "platform", "interfaces", "integration", "features"]
    n = 0
    for d in dirs:
        base = os.path.join(root, d)
        for _, _, files in os.walk(base):
            n += sum(1 for f in files if f.endswith((".h", ".cpp")))
    return n


def fact_delivery(root):
    """DELIVERY.md 功能表数据行数 + 纯 ✅ 数 + 🤖 数。

    口径（与文档既有表述一致）：58 行 = 49 项"完全自动化通过" + 9 项"标注 🤖"。
    有 4 项（B3/C1/I6/I8）状态里同时写了 ✅ 和 🤖，语义是"已有进程内断言、
    另需真实输入注入复核"——这类计入 🤖 组，**不**重复计入"完全自动化通过"。
    所以"纯 ✅"= 含 ✅ 且不含 🤖 的行数。
    """
    text = read(os.path.join(root, "docs", "test", "DELIVERY.md"))
    start = text.find("## 一、P0 功能清单")
    end = text.find("## 二·五")
    seg = text[start:end] if start >= 0 and end > start else text
    rows = parse_table_rows(seg, r"^[A-J]\d+[a-z]?$")
    pure_ok = sum(1 for c in rows if "✅" in (c[-1] if c else "") and "🤖" not in (c[-1] if c else ""))
    em_n = sum(1 for c in rows if "🤖" in (c[-1] if c else ""))
    return len(rows), pure_ok, em_n


def fact_menu_items(root):
    """PetMenu.qml 中实际可点的菜单项文案（MenuItem 的 text，排除分隔符）。"""
    text = read(os.path.join(root, "ui", "qml", "PetMenu.qml"))
    # 逐块取 MenuItem { ... text: "..." }，避免误抓 MenuSeparator
    items = []
    for block in re.finditer(r"MenuItem\s*\{([^}]*)\}", text):
        m = re.search(r'text:\s*"([^"]+)"', block.group(1))
        if m:
            items.append(m.group(1))
    return items


def fact_read_order(root):
    """AI_WORK_GUIDE 阅读顺序表格中"指向真实文档"的行数。

    只统计带链接的行：`| 8 | 本文余下部分 | ...` 这类无链接的续行不计入，
    `5b` / `5c` / `7b` 是对同一份文档的补充说明行、有链接，计入。
    与 check-doc-sync.py 的 READ_ORDER_RE 保持同一口径（那边也是要求有链接）。

    序号用 `\\d+[a-z]?`：2026-12-13 我加了 `5c` 行，而这里原先只认 `\\d+b?`，
    于是那行被**静默跳过**，计数停在 11 且不报错。**漏匹配必须是不可能的**，
    否则"表里有什么"这件事就变成靠肉眼数。
    """
    text = read(os.path.join(root, "docs", "dev", "AI_WORK_GUIDE.md"))
    return len(re.findall(r"^\|\s*\d+[a-z]?\s*\|\s*\[[^\]]+\]\([^)]+\)", text, re.M))


# ---------- 各项检查 ----------

def check_tasks(root, errors):
    print("[1] 任务数与状态分布")
    n, dist = fact_tasks(root)
    ok_n = dist.get("已交付", 0)
    print(f"  事实源：TASKS.md = {n} 条任务（已交付 {ok_n}）")

    # 总纲「任务表」行：| 任务表 | 57 个任务：43 已交付 / 7 提出 / 1 已评审 / 1 方案待评估 / 5 搁置 |
    p = os.path.join(root, "docs", "handoff", "AI-接手总纲.md")
    text = read(p)
    m = re.search(r"\|\s*任务表\s*\|\s*(\d+)\s*个任务[：:]\s*(\d+)\s*已交付", text)
    if not m:
        fail(errors, "总纲未找到「| 任务表 | N 个任务：M 已交付」格式的声明行")
    else:
        d_n, d_ok = int(m.group(1)), int(m.group(2))
        line = m.group(0)
        if d_n != n:
            fail(errors, f"总纲声明 {d_n} 个任务，实际 {n} 条")
        elif d_ok != ok_n:
            fail(errors, f"总纲声明 {d_ok} 已交付，实际 {ok_n} 条")
        else:
            # 状态分布：逐个状态比对（只校验总纲里写出来的那些，避免漏项）
            bad = []
            for status, declared in re.findall(r"(\d+)\s*(已交付|提出|已评审|方案待评估|搁置|开发中|待验证)", line):
                cnt = dist.get(declared, 0)
                if int(status) != cnt:
                    bad.append(f"{declared} 声明 {status} / 实际 {cnt}")
            if bad:
                fail(errors, f"总纲任务状态分布不符：{'；'.join(bad)}")
            else:
                ok(f"总纲 = {d_n} 个任务 / {d_ok} 已交付（状态分布一致）")

    # TASKS.md 自身统计表的"任务总数"也必须一致
    t = read(os.path.join(root, "docs", "dev", "TASKS.md"))
    m2 = re.search(r"\|\s*任务总数\s*\|\s*(\d+)\s*\|", t)
    if not m2:
        fail(errors, "TASKS.md 统计表缺少「任务总数」行")
    elif int(m2.group(1)) != n:
        fail(errors, f"TASKS.md 统计表任务总数 = {m2.group(1)}，实际 {n} 条")
    else:
        ok(f"TASKS.md 统计表任务总数 = {n}")


def check_cpp_files(root, errors):
    print("[2] 代码规模（C++ 文件数）")
    n = fact_cpp_files(root)
    print(f"  事实源：实扫 app/core/platform/interfaces/integration/features = {n} 个 .h/.cpp")
    p = os.path.join(root, "docs", "handoff", "AI-接手总纲.md")
    text = read(p)
    m = re.search(r"(\d+)\s*个\s*C\+\+\s*文件", text)
    if not m:
        fail(errors, "总纲未找到「N 个 C++ 文件」的规模声明")
        return
    got = int(m.group(1))
    if got != n:
        fail(errors, f"总纲声明 {got} 个 C++ 文件，实际 {n} 个")
    else:
        ok(f"总纲 = {got} 个 C++ 文件")


def check_delivery(root, errors):
    print("[3] 交付条目数与状态计数")
    total, ok_n, em_n = fact_delivery(root)
    print(f"  事实源：DELIVERY.md 功能表 = {total} 行（纯 ✅ {ok_n} / 🤖 {em_n}）")

    checks = [
        ("README.md", r"\|\s*交付项\s*\|\s*(\d+)\s*项功能条目[：:]\s*(\d+)\s*项完全自动化通过"),
        ("docs/handoff/AI-接手总纲.md", r"\|\s*交付清单\s*\|\s*(\d+)\s*项功能条目[：:]\s*(\d+)\s*项完全自动化通过"),
    ]
    for rel, pattern in checks:
        path = os.path.join(root, rel)
        if not os.path.isfile(path):
            fail(errors, f"{rel} 不存在")
            continue
        m = re.search(pattern, read(path))
        if not m:
            fail(errors, f"{rel}：未找到「N 项功能条目：M 项完全自动化通过」的声明")
            continue
        d_total, d_ok = int(m.group(1)), int(m.group(2))
        if d_total != total:
            fail(errors, f"{rel} 声明 {d_total} 项功能条目，DELIVERY 实际 {total} 行")
        elif d_ok != ok_n:
            fail(errors, f"{rel} 声明 {d_ok} 项自动化通过，DELIVERY 实际 ✅ {ok_n} 行")
        else:
            ok(f"{rel} = {d_total} 项 / {d_ok} 项通过")


def check_menu(root, errors):
    print("[4] 右键菜单项（PetMenu.qml ↔ TESTING.md T2）")
    items = fact_menu_items(root)
    if not items:
        fail(errors, "PetMenu.qml 未解析到任何 MenuItem 文案")
        return
    print(f"  事实源：PetMenu.qml = {len(items)} 项 → {' / '.join(items)}")

    p = os.path.join(root, "docs", "test", "TESTING.md")
    text = read(p)
    m = re.search(r"###\s*T2\s*右键菜单.*?(?=\n###|\Z)", text, re.S)
    if not m:
        fail(errors, "TESTING.md 未找到 T2 右键菜单小节")
        return
    sec = m.group(0)
    # 取"操作"列里描述菜单项的那一行，检查每个实际菜单项文案都出现
    missing = [it for it in items if it not in sec]
    if missing:
        fail(errors, f"TESTING.md T2 未提及实际菜单项：{'、'.join(missing)}（菜单已变更，需同步 T2 步骤）")
    else:
        ok(f"TESTING.md T2 覆盖全部 {len(items)} 个菜单项")

    # 反向：T2 不应再把"切换大小"当作**可点操作**。
    # 注意不能简单搜全文——T2 里合法地写着"（T-213 去掉「切换大小」，设置页已有）"，
    # 那是在解释"为什么没有这一项"，属于正确表述。因此：
    #   - 只看表格的"操作"列（第 2 列），不看"预期"列的说明；
    #   - 该行若含否定词（去掉/移除/删除/没有/不），视为说明性文字，跳过。
    NEG_WORDS = ("去掉", "移除", "删除", "没有", "不再", "无需")
    stale = []
    for line in sec.split("\n"):
        line = line.strip()
        if not line.startswith("|"):
            continue
        cells = [c.strip() for c in line.strip("|").split("|")]
        if len(cells) < 3:
            continue
        action = cells[1]                      # 操作列
        if "切换大小" not in action:
            continue
        if any(w in line for w in NEG_WORDS):
            continue                           # 说明性文字，不是可点项
        stale.append(action)
    if stale:
        fail(errors, f"TESTING.md T2 仍把已不存在的菜单项当作可点操作：{stale[0]}")


def check_read_order(root, errors):
    """README 若在散文里提"共 N 项"，必须等于阅读顺序表的实际行数。

    **不强制 README 必须写这个数字**（T-245 放宽）。原先要求必须有
    「把该读的文档读完（共 N 项」这句，导致 README 平白多一个要跟着改的副本——
    而每多一个副本就多一处会不同步的地方，这与"单一事实源"的初衷相反。

    现在的口径：**写了就必须对，不写不罚**。阅读顺序表（AI_WORK_GUIDE）才是
    唯一事实源，README 只负责指过去。
    """
    print("[5] 阅读文档项数（README 散文 ↔ AI_WORK_GUIDE 阅读顺序）")
    n = fact_read_order(root)
    print(f"  事实源：AI_WORK_GUIDE 阅读顺序 = {n} 行")
    p = os.path.join(root, "README.md")
    m = re.search(r"把该读的文档读完（共\s*(\d+)\s*项", read(p))
    if not m:
        ok(f"README 未重复声明项数（事实源 {n} 行）")
        return
    got = int(m.group(1))
    if got != n:
        fail(errors, f"README 写「共 {got} 项」，AI_WORK_GUIDE 阅读顺序实际 {n} 行")
    else:
        ok(f"README = 共 {got} 项")


def check_ledger_prose(root, errors):
    """[6] 台账叙述里的数字：禁止残留已被订正的错误值（T-228）。

    背景：T-226 中途曾把交付条目误改为 57/48（统计脚本漏掉 `~~C4~~` 行所致），
    随后只把 README 与总纲改回 58/49，**台账叙述（TASKS 描述列 / DIRECTIVES 落地行 /
    REQ 验收表）里的错误值漏改**，造成"正文对、台账错"的分裂——比全错更难排查，
    因为读者不知道该信哪一处。

    本项不解析语义，只做"禁止出现特定错误串"的形态断言：规则单一，误伤面小。
    若将来确实需要写这些数字（例如记录"当时误判为 X"），必须同时带上订正说明，
    届时请把该串从 BANNED 中移除并说明理由，而不是绕开本检查。
    """
    print("[6] 台账叙述中的数字（禁止残留已订正的错误值）")

    # (相对路径, 错误串, 正确值说明)
    BANNED = [
        ("docs/dev/TASKS.md", "54/41 → 55/42", "任务数应为 57/43（T-228 订正）"),
        ("docs/dev/TASKS.md", "58/49 → 57/48", "交付条目经核对维持 58/49，未变更（T-228 订正）"),
        ("docs/DIRECTIVES.md", "→ **55 / 42**", "任务数应为 57 / 43（T-228 订正）"),
        ("docs/DIRECTIVES.md", "→ **57 / 48**", "交付条目维持 58 / 49，未变更（T-228 订正）"),
        ("docs/dev/requirements/REQ-226-doc-fact-drift.md", "共 57 行；其中 48 行 ✅", "应为 58 行 / 49 行纯 ✅（T-228 订正）"),
        ("docs/dev/requirements/REQ-226-doc-fact-drift.md", "按 57 项统计", "应为按 58 行（表格实际行数）统计（T-228 订正）"),
    ]

    hit = 0
    for rel, bad, why in BANNED:
        path = os.path.join(root, rel)
        if not os.path.isfile(path):
            fail(errors, f"{rel} 不存在（台账叙述校验所需）")
            hit += 1
            continue
        text = read(path)
        if bad in text:
            # 定位行号，方便直接跳过去改
            for i, line in enumerate(text.split("\n"), 1):
                if bad in line:
                    fail(errors, f"{rel}:{i} 残留错误数字「{bad}」——{why}")
                    hit += 1
                    break
    if hit == 0:
        ok(f"{len(BANNED)} 处已订正的错误数字均未残留")


def main():
    bad = _cliargs.reject_unknown(sys.argv, script_name="check-doc-facts.py")
    if bad:
        return bad
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(
        os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    root = os.path.normpath(root)
    print(f"文档事实校验  项目根：{root}\n")

    required = [
        "docs/dev/TASKS.md", "docs/test/DELIVERY.md", "README.md",
        "docs/handoff/AI-接手总纲.md", "docs/test/TESTING.md",
        "docs/dev/AI_WORK_GUIDE.md", "ui/qml/PetMenu.qml",
    ]
    missing = [r for r in required if not os.path.isfile(os.path.join(root, r))]
    if missing:
        print("❌ 缺少事实源文件，无法校验：")
        for m in missing:
            print(f"   - {m}")
        return 2

    errors = []
    for fn in (check_tasks, check_cpp_files, check_delivery, check_menu, check_read_order, check_ledger_prose):
        fn(root, errors)

    print()
    if errors:
        print(f"❌ 发现 {len(errors)} 处文档与实况不符：")
        for e in errors:
            print(f"   - {e}")
        print("\n提示：这些都是「散文里写的数字/清单」，改代码或加任务后必须同步；")
        print("      不要再靠肉眼核对——本脚本就是为此存在的（D-27）。")
        return 1
    print("✅ 文档事实校验通过：任务数、代码规模、交付条目、右键菜单、阅读项数、台账叙述均与实况一致")
    return 0


if __name__ == "__main__":
    sys.exit(main())
