#!/usr/bin/env python3
"""文档事实校验：防止"散文里的数字"与代码/台账实况脱节（铁律 17 + 铁律 18）。

检查五类事实：
  1. 任务数 —— TASKS.md 实际任务行数、各状态计数，必须与 README / 指南 的声明一致。
  2. 代码规模 —— 仓库实际 .h/.cpp 文件数，必须与指南"规模参考"的声明一致。
  2b. 规模参考的其余数字 —— 同一句话里的 QML 文件数、Markdown 份数。
      2026-12-14 补：原来只校验 C++ 文件数，而同一句话里还有这两个数字，
      实测分别是 16 / 36，文档写的是 13 / 34——**一个句子里的三个数字只有一个被守着**。
  3. 交付条目 —— DELIVERY.md 功能表实际行数与 ✅/🤖 计数，必须与 README / 指南一致。
  4. 台账叙述 —— TASKS 描述列 / DIRECTIVES 落地行 / REQ 验收表里，禁止残留已订正的错误数字（T-228）。
  另附：阅读文档项数 —— README 若声明"共 N 项"，必须等于 AI_WORK_GUIDE 阅读顺序行数
       （**不声明不罚**，避免 README 平白多一个要跟着改的副本，T-245）。

⚠ 声明处的承载文档（2026-12-15 / T-301 变更）：
  这些数字原先分散在 `docs/handoff/AI-接手总纲.md`，而那份文档是 GUIDE 的**摘录副本**——
  "同一信息两处维护、只有一处有门禁"是 D-45 记录过的老毛病，根治办法是**只留一处**。
  总纲已删除，六个数字（任务数 / C++ 文件数 / QML 数 / Markdown 份数 / 交付条目 / 版本号）
  统一由 `AI_WORK_GUIDE.md` 的「当前状态」表承载。判据本身一条没改，只换了承载位置。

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
    """TASKS.md 任务行数 + 状态分布。状态列 = 第 6 列（idx 5）。

    ⚠ 状态列**必须归一化**再统计（2026-12-15 T-301 实测）：
      实际写的是 `**待确认（用户暂缓）**`——带加粗、带括号补注。
      若照原样当 key，`dist["待确认"]` 恒为 0，于是"指南声明 1、实际 0"永远 FAIL，
      而看文档的人会以为是指南写错了。**判据必须按语义取状态词，不按原始串匹配**。
      归一化做三件事：去 `**` 强调、去掉括号内的补充说明、去掉 `·` 之后的告知去向。
      后者是 2026-12-16 新增的：状态写成 `待确认·告知#7` 时，`·` 前面那一段
      才是状态本身，后半段是给 check-doc-sync [12] 用的告知指针，
      不参与状态分布统计（否则 `dist["待确认"]` 又会变成 0，同一类错误重犯一次）。
    """
    path = os.path.join(root, "docs", "dev", "TASKS.md")
    rows = parse_table_rows(read(path), r"^T-\d+$")
    dist = {}
    for c in rows:
        status = c[5] if len(c) > 5 else ""
        status = status.replace("*", "").strip()
        status = re.sub(r"[（(].*?[）)]", "", status).strip()
        status = status.split("·")[0].strip()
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



def fact_read_order(root):
    """AI_WORK_GUIDE 阅读顺序表格中"指向真实文档"的行数。

    只统计带链接的行：`| 8 | 本文余下部分 | ...` 这类无链接的续行不计入，
    `5b` / `5c` / `7b` 是对同一份文档的补充说明行、有链接，计入。
    与 check-doc-sync.py 的 READ_ORDER_RE 保持同一口径（那边也是要求有链接）。

    序号用 `\\d+[a-z]?`：2026-12-13 我加了 `5c` 行，而这里原先只认 `\\d+b?`，
    于是那行被**静默跳过**，计数停在 11 且不报错。**漏匹配必须是不可能的**，
    否则"表里有什么"这件事就变成靠肉眼数。
    """
    text = read(os.path.join(root, "AI_WORK_GUIDE.md"))
    return len(re.findall(r"^\|\s*\d+[a-z]?\s*\|\s*\[[^\]]+\]\([^)]+\)", text, re.M))


def fact_task_table_shape(root):
    """TASKS.md 任务表的**结构**问题：行数之外的东西。

    返回 (问题列表, 每个表格的表头列数映射)。

    为什么需要这条（2026-12-14 实测发现）：
      T-267 那一行的末尾被写成了 `... | D-51 || T-301 | 通知中心 | ... |`，
      即**两条任务挤在同一行**。parse_table_rows 只看首列是否匹配 `T-\\d+`，
      首列是 T-267 → 整行算一条，T-301 被**静默吞掉**。
      于是 fact_tasks 报 95，而文档统计表也写 95 —— **两个错误互相印证，全绿**。
      修好后实际是 96 条。

    这就是 D-44「总数只回答"有没有"，分布才回答"是什么"」的又一次实例：
    **"总数两边相等"和"每一条都在"是两件事**，而同源错误会让前者永远相等。
    所以不能只比总数，必须直接检查表格本身长没长歪。
    """
    path = os.path.join(root, "docs", "dev", "TASKS.md")
    lines = read(path).split("\n")
    problems = []

    # 逐表格检查：找到表头行，取它的列数作为该表的标准列数
    expect = None
    table_start = 0
    for idx, raw in enumerate(lines, 1):
        s = raw.strip()
        if not s.startswith("|"):
            expect = None                      # 表格结束，重置
            continue
        cells = split_md_row(s)
        if expect is None:
            # 表头判定：首列恰好是 "ID"
            if cells and cells[0].replace("~~", "").strip() == "ID":
                expect = len(cells)
                table_start = idx
            continue
        # 数据行：列数必须与表头一致
        if len(cells) != expect:
            problems.append(
                f"TASKS.md:{idx} 列数 {len(cells)} ≠ 表头 {expect}"
                f"（第 {table_start} 行起的表）——疑似两行被挤成一行：{s[:60]}…"
            )
        # 数据行首列必须是单个任务 ID：`T-267 || T-301` 拆开后首列仍是 T-267，
        # 但整行里会多出一个"长得像首列"的片段，用列数已能抓到；
        # 这里再补一条更直接的证据，便于人一眼看懂。
        if re.search(r"\|\s*\|\s*T-\d+\s*\|", s):
            problems.append(f"TASKS.md:{idx} 一行内出现 `|| T-xxx |`，两条任务被挤在同一行")
    return problems


def split_md_row(line):
    """按 Markdown 语义拆分表格行：`\\|` 是转义竖线，不是分隔符。

    为什么单独写一个：TASKS.md 里有 `conv-set-api <baseUrl>\\|<model>\\|<key>`
    这种写法（T-237），用 `line.split("|")` 会把它拆成多列，
    于是"列数不符"会误报一堆。**转义竖线在 Markdown 表格里是合法内容**。
    """
    s = line.strip()
    if s.startswith("|"):
        s = s[1:]
    if s.endswith("|") and not s.endswith("\\|"):
        s = s[:-1]
    parts, cur, i = [], "", 0
    while i < len(s):
        if s[i] == "\\" and i + 1 < len(s) and s[i + 1] == "|":
            cur += "|"          # 转义竖线，归入当前列的内容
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


# ---------- 各项检查 ----------

def check_tasks(root, errors):
    print("[1] 任务数与状态分布")
    n, dist = fact_tasks(root)
    ok_n = dist.get("已交付", 0)
    print(f"  事实源：TASKS.md = {n} 条任务（已交付 {ok_n}）")

    # 声明行形如：| 任务表 | **121 个任务：109 已交付 / 0 开发中 / ...** |
    # ⚠ 必须容忍 `**` 加重（表格里数字加粗是可读性需要，不是格式错误）——
    #   2026-12-15 T-301 迁移到指南时，指南把这行加粗了，于是正则「找不到声明行」，
    #   报错信息看起来像"文档没写"，实际是"写了但带 ** 没匹配上"。
    p = os.path.join(root, "AI_WORK_GUIDE.md")
    text = read(p)
    m = re.search(r"\|\s*任务表\s*\|\s*\*{0,2}\s*(\d+)\s*个任务[：:]\s*(\d+)\s*已交付", text)
    if not m:
        fail(errors, "AI_WORK_GUIDE 未找到「| 任务表 | N 个任务：M 已交付」格式的声明行")
    else:
        d_n, d_ok = int(m.group(1)), int(m.group(2))
        # 取**整行**做分布比对：m.group(0) 只到「109 已交付」为止，
        # 后面的「4 提出 / 1 已评审 / ...」全在匹配之外，用它比对等于只查了两个状态。
        ls = text.rfind("\n", 0, m.start()) + 1
        le = text.find("\n", m.end())
        line = text[ls:le if le >= 0 else len(text)]
        if d_n != n:
            fail(errors, f"AI_WORK_GUIDE 声明 {d_n} 个任务，实际 {n} 条")
        elif d_ok != ok_n:
            fail(errors, f"AI_WORK_GUIDE 声明 {d_ok} 已交付，实际 {ok_n} 条")
        else:
            # 状态分布：逐个状态比对（只校验指南里写出来的那些，避免漏项）
            bad = []
            for status, declared in re.findall(r"(\d+)\s*(已交付|提出|已评审|方案待评估|搁置|开发中|待验证|待确认|已撤销)", line):
                cnt = dist.get(declared, 0)
                if int(status) != cnt:
                    bad.append(f"{declared} 声明 {status} / 实际 {cnt}")
            if bad:
                fail(errors, f"AI_WORK_GUIDE 任务状态分布不符：{'；'.join(bad)}")
            else:
                ok(f"AI_WORK_GUIDE = {d_n} 个任务 / {d_ok} 已交付（状态分布一致）")

    # TASKS.md 自身统计表的"任务总数"也必须一致
    t = read(os.path.join(root, "docs", "dev", "TASKS.md"))
    m2 = re.search(r"\|\s*任务总数\s*\|\s*(\d+)\s*\|", t)
    if not m2:
        fail(errors, "TASKS.md 统计表缺少「任务总数」行")
    elif int(m2.group(1)) != n:
        fail(errors, f"TASKS.md 统计表任务总数 = {m2.group(1)}，实际 {n} 条")
    else:
        ok(f"TASKS.md 统计表任务总数 = {n}")

    # [1b] 表格结构完整性——**不能只比总数**
    # 2026-12-14 实测：T-267 行尾写成 `... | D-51 || T-301 | ...`，两条任务挤一行。
    # 首列是 T-267 → 整行算一条，T-301 被静默吞掉 → 脚本数出 95、文档也写 95，
    # **两个错误互相印证，全绿放行**。修好后实际 96 条。
    # 这是 D-44 的老坑换了个位置：总数只回答"有没有"，表格长没长歪得单独查。
    problems = fact_task_table_shape(root)
    if problems:
        for p_ in problems:
            fail(errors, p_)
    else:
        ok("TASKS.md 各表格列数与表头一致，无挤行")


def check_cpp_files(root, errors):
    print("[2] 代码规模（C++ 文件数）")
    n = fact_cpp_files(root)
    print(f"  事实源：实扫 app/core/platform/interfaces/integration/features = {n} 个 .h/.cpp")
    p = os.path.join(root, "AI_WORK_GUIDE.md")
    text = read(p)
    m = re.search(r"(\d+)\s*个\s*C\+\+\s*文件", text)
    if not m:
        fail(errors, "AI_WORK_GUIDE 未找到「N 个 C++ 文件」的规模声明")
        return
    got = int(m.group(1))
    if got != n:
        fail(errors, f"AI_WORK_GUIDE 声明 {got} 个 C++ 文件，实际 {n} 个")
    else:
        ok(f"AI_WORK_GUIDE = {got} 个 C++ 文件")


def fact_qml_files(root):
    """ui/qml 下的 .qml 文件数（总纲"规模参考"里的第二个数字）。"""
    base = os.path.join(root, "ui", "qml")
    if not os.path.isdir(base):
        return 0
    n = 0
    for _, _, files in os.walk(base):
        n += sum(1 for f in files if f.endswith(".qml"))
    return n


def fact_md_files(root):
    """全部 Markdown 份数（docs/ 递归 + 仓库根目录一层）。

    2026-12-14 改口径：原来只数 `docs/` 下的 .md。用户要求把 AI 接手的入口文档
    `AI_WORK_GUIDE.md` 从 `docs/dev/` 移到**仓库根目录**后，只数 docs/ 就少一份，
    而这个数字描述的是"这个项目有多少份文档"——入口文档当然算文档。
    **口径必须跟它描述的那句话一致**：原实现是抄了"项目有几份"的措辞、
    写的是"docs 下有几份"的代码。这类错最麻烦的地方是它**平时看起来是对的**。
    """
    n = 0
    docs = os.path.join(root, "docs")
    if os.path.isdir(docs):
        for _, dirnames, files in os.walk(docs):
            # tasks/ 是任务卡（每任务一张，门禁产物，随任务增长），不计入"项目文档份数"
            # ——那份数描述的是"接手要读的文档"，任务卡不是阅读文档（T-962/D-83）。
            # archive/ 是冷内容归档（D-120/T-1002），追溯时才读，同样不计入接手阅读份数。
            dirnames[:] = [d for d in dirnames if d not in ("__pycache__", "tasks", "archive")]
            n += sum(1 for f in files if f.endswith(".md"))
    # 根目录一层（不递归）：AI_WORK_GUIDE.md、README.md 在这里
    for f in os.listdir(root):
        if f.endswith(".md") and os.path.isfile(os.path.join(root, f)):
            n += 1
    return n


def check_scale_numbers(root, errors):
    """[2b] 规模参考里的另两个数字：QML 文件数、Markdown 份数。

    为什么单独补这一项（2026-12-14）：
      `check_cpp_files()` 只校验了"66 个 C++ 文件"，而同一句话里还有
      "13 个 QML 文件"和"34 份 Markdown"——**实测分别是 16 和 36，两个都是错的**，
      且从来没有任何门禁查过。用户 2026-12-14 的要求正是"检查规则是否都能按预期执行"，
      而这是同一个形状：**一个句子里的三个数字，只有一个被守着**。
      读者会认为"这句话是被校验过的"，于是另外两个错值一直没人发现。
    """
    print("[2b] 规模参考的其余数字（QML / Markdown）")
    p = os.path.join(root, "AI_WORK_GUIDE.md")
    if not os.path.isfile(p):
        fail(errors, "AI_WORK_GUIDE 不存在，无法校验规模数字")
        return
    text = read(p)

    qml_n = fact_qml_files(root)
    md_n = fact_md_files(root)

    m = re.search(r"(\d+)\s*个\s*QML\s*文件", text)
    if not m:
        fail(errors, "AI_WORK_GUIDE 未找到「N 个 QML 文件」的声明")
    else:
        got = int(m.group(1))
        if got != qml_n:
            fail(errors, f"AI_WORK_GUIDE 声明 {got} 个 QML 文件，实际 {qml_n} 个")
        else:
            ok(f"AI_WORK_GUIDE = {got} 个 QML 文件")

    m = re.search(r"(\d+)\s*份\s*Markdown", text)
    if not m:
        fail(errors, "AI_WORK_GUIDE 未找到「N 份 Markdown」的声明")
    else:
        got = int(m.group(1))
        if got != md_n:
            fail(errors, f"AI_WORK_GUIDE 声明 {got} 份 Markdown，实际 {md_n} 份")
        else:
            ok(f"AI_WORK_GUIDE = {got} 份 Markdown")


def check_delivery(root, errors):
    print("[3] 交付条目数与状态计数")
    total, ok_n, em_n = fact_delivery(root)
    print(f"  事实源：DELIVERY.md 功能表 = {total} 行（纯 ✅ {ok_n} / 🤖 {em_n}）")

    checks = [
        ("README.md", r"\|\s*交付项\s*\|\s*(\d+)\s*项功能条目[：:]\s*(\d+)\s*项完全自动化通过"),
        # 2026-12-15 T-301：原指向总纲，改为指南（承载「| 交付清单 |」那一行）
        ("AI_WORK_GUIDE.md", r"\|\s*交付清单\s*\|\s*\*{0,2}\s*(\d+)\s*项功能条目[：:]\s*(\d+)\s*项完全自动化通过"),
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



def check_pool_count(root, errors):
    """候选需求条数：`待您处理.md` 里写的「N 条候选需求」必须等于 ROADMAP 第五节的实际条数。

    ## 为什么加这一项（T-298）

    2026-12-15 全仓审计时发现 `docs/todo/待您处理.md` 写的是「127 条候选需求」，
    而 `ROADMAP.md` 第五节与生成的 `需求路线图.html` 实际都是 **131 条**。
    这个数字是用户唯一的行动入口（"要不要标注优先级"），报小了会让人以为
    "快标完了"，报大了又显得收不完——两种都错，而且**没有任何门禁在看它**。

    判据只认「第五节里首列是 R-\\d+ 的表格行」——这和 `gen-html-docs.py` 的
    `parse_pool()` 用的是同一形状，两处口径必须一致，否则页面和文档会各说各话。
    """
    print("[7] 候选需求条数")
    roadmap = os.path.join(root, "docs/dev/ROADMAP.md")
    if not os.path.isfile(roadmap):
        fail(errors, "docs/dev/ROADMAP.md 不存在")
        return
    text = read(roadmap)
    sec = re.search(r"^##\s*五、候选需求池[^\n]*\n(.*?)(?=^##\s|\Z)",
                    text, re.M | re.S)
    if not sec:
        fail(errors, "ROADMAP.md 里找不到「## 五、候选需求池」小节")
        return
    ids = re.findall(r"^\|\s*(R-\d+)\s*\|", sec.group(1), re.M)
    actual = len(set(ids))
    groups = re.findall(r"^###\s+([A-Z])\s*组", sec.group(1), re.M)
    print(f"  事实源：ROADMAP 第五节 = {actual} 条（{len(groups)} 组）")
    if actual == 0:
        fail(errors, "ROADMAP 第五节解析出 0 条候选需求，解析口径可能坏了")
        return

    decls = [
        ("docs/todo/待您处理.md",
         r"第五节有\s*(\d+)\s*条候选需求"),
    ]
    for rel, pattern in decls:
        path = os.path.join(root, rel)
        if not os.path.isfile(path):
            fail(errors, f"{rel} 不存在")
            continue
        m = re.search(pattern, read(path))
        if not m:
            print(f"  · {rel} 未声明条数，跳过")
            continue
        declared = int(m.group(1))
        if declared != actual:
            fail(errors, f"{rel} 写的是 {declared} 条候选需求，ROADMAP 实际 {actual} 条")
        else:
            ok(f"{rel} = {declared} 条")


def check_version(root, errors):
    """版本号：文档里写的 `vX.Y.Z` 必须等于 `CMakeLists.txt` 的 `project(VERSION)`。

    ## 为什么加这一项（T-298）

    2026-12-15 全仓审计时发现：`CMakeLists.txt` 已是 **0.4.0**，而
    `AI_WORK_GUIDE.md` 与 `docs/handoff/AI-接手总纲.md` 两份核心文档都还写着 **v0.3.0**，
    总纲的安装包字段也还是 `Setup-0.3.0.exe`（13.8 MB）。这两份恰好是"接手者最先读、
    也最信"的文档——版本号错了，后面所有"当前状态"的可信度都要打折。
    （总纲已于 T-301 删除并并入指南，现在只剩指南一处需守。）

    原有 `check-doc-facts.py` 覆盖了任务数 / 代码规模 / 交付条目 / 阅读项数，
    **唯独漏了版本号**，所以这个漂移一路无人拦。

    ## 判据只认一个形状

    只校验「`| 版本 | **vX.Y.Z**...`」这种表格行（README / 指南 / 总纲用的都是它）。
    不扫描全文所有 `X.Y.Z`——那样会把 Windows SDK `10.0.22621.0`、
    Qt `5.15.2` 之类的**环境版本**误判成产品版本。**宁可只查一处，也不能查错**。
    """
    print("[6] 产品版本号")
    cmake = os.path.join(root, "CMakeLists.txt")
    if not os.path.isfile(cmake):
        fail(errors, "CMakeLists.txt 不存在，无法取版本事实源")
        return
    m = re.search(r"project\s*\(\s*DeskMate\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)",
                  read(cmake))
    if not m:
        fail(errors, "CMakeLists.txt 里找不到 project(DeskMate VERSION x.y.z)")
        return
    actual = m.group(1)
    print(f"  事实源：CMakeLists.txt = {actual}")

    # 声明处：表格行「| 版本 | **vX.Y.Z** ...」
    checks = [
        ("README.md", r"\|\s*版本\s*\|\s*[^|]*?v([0-9]+\.[0-9]+\.[0-9]+)"),
        ("AI_WORK_GUIDE.md", r"\|\s*版本\s*\|\s*[^|]*?v([0-9]+\.[0-9]+\.[0-9]+)"),
    ]
    for rel, pattern in checks:
        path = os.path.join(root, rel)
        if not os.path.isfile(path):
            fail(errors, f"{rel} 不存在")
            continue
        mm = re.search(pattern, read(path))
        if not mm:
            # 不强制每份文档都写版本（T-245 的同类放宽）：写了就必须对。
            print(f"  · {rel} 未声明版本，跳过")
            continue
        declared = mm.group(1)
        if declared != actual:
            fail(errors, f"{rel} 写的是 v{declared}，CMakeLists.txt 实际 {actual}")
        else:
            ok(f"{rel} = v{declared}")

    # 安装包文件名里也带版本号，是同一类漂移的第二个落点。
    pkg_checks = [
        ("README.md", r"DeskMate-Setup-([0-9]+\.[0-9]+\.[0-9]+)\.exe"),
        ("AI_WORK_GUIDE.md", r"DeskMate-Setup-([0-9]+\.[0-9]+\.[0-9]+)\.exe"),
    ]
    for rel, pattern in pkg_checks:
        path = os.path.join(root, rel)
        if not os.path.isfile(path):
            continue
        for ver in set(re.findall(pattern, read(path))):
            if ver != actual:
                fail(errors,
                     f"{rel} 提到安装包 Setup-{ver}.exe，"
                     f"与当前版本 {actual} 不一致（旧产物应标注为历史）")
            else:
                ok(f"{rel} 安装包名 = Setup-{ver}.exe")

    # T-1007：版本单一事实源闭环——C++ 不得手写版本副本，必须经 DESKMATE_VERSION 宏注入。
    for rel in ("app/main.cpp", "app/selftest_main.cpp"):
        path = os.path.join(root, rel)
        if not os.path.isfile(path):
            continue
        src = read(path)
        if re.search(r'setApplicationVersion\(QStringLiteral\("\d', src):
            fail(errors, f"{rel} 手写版本副本（必须用 DESKMATE_VERSION 宏，事实源 project(VERSION)）")
        elif "DESKMATE_VERSION" not in src:
            fail(errors, f"{rel} 未使用 DESKMATE_VERSION 宏注入版本")
        else:
            ok(f"{rel} 版本经 DESKMATE_VERSION 注入")
    if 'DESKMATE_VERSION="${PROJECT_VERSION}"' not in read(cmake):
        fail(errors, "CMakeLists.txt 缺 DESKMATE_VERSION=\"${PROJECT_VERSION}\" 编译定义（版本单源断裂）")
    else:
        ok("CMake 经 PROJECT_VERSION 注入 DESKMATE_VERSION")


def check_read_order(root, errors):
    """阅读顺序项数：**任何**声明「共 N 项」的地方都必须等于实际行数。

    **不强制必须声明这个数字**（T-245 放宽）。原先要求 README 必须有
    「把该读的文档读完（共 N 项」这句，导致 README 平白多一个要跟着改的副本——
    而每多一个副本就多一处会不同步的地方，这与"单一事实源"的初衷相反。
    现在的口径：**写了就必须对，不写不罚**。阅读顺序表（AI_WORK_GUIDE）是唯一事实源。

    ⚠ 2026-12-14 修：原来只查 README 一处，而**总纲也写着"共 13 项"**。
    实测把总纲改成"共 99 项"，`check-doc-facts.py` 报 ✅ 通过——
    这是"同一信息两处维护、只有一处有门禁"的典型漏洞，比完全没有门禁更糟：
    它让人以为这个数字是被守着的，于是不去核对第二处。

    判据改为**扫描所有主手册里的「共 N 项」**，全部必须等于实际行数。
    （2026-12-15 T-301 删掉总纲后，这个副本身就不存在了；SCAN 逻辑保留，
    防的是将来又有人复制一份。）
    """
    print("[4] 阅读文档项数（README ↔ AI_WORK_GUIDE 阅读顺序）")
    n = fact_read_order(root)
    print(f"  事实源：AI_WORK_GUIDE 阅读顺序 = {n} 行")

    # 所有会声明"共有几项"的主手册。新增副本必须加进来——
    # 但更推荐不写这个数字（见 docstring 的"不写不罚"）。
    # 2026-12-15 T-301：总纲已删除，WATCH 只剩 README。
    WATCH = ("README.md", "AI_WORK_GUIDE.md")
    declared_any = False
    for rel in WATCH:
        path = os.path.join(root, rel)
        if not os.path.isfile(path):
            continue
        text = read(path)
        # README 用「把该读的文档读完（共 N 项」，总纲用「共 N 项、约 M 分钟」
        hits = re.findall(r"共\s*(\d+)\s*项", text)
        if not hits:
            continue          # 不写不罚
        declared_any = True
        for raw in set(hits):
            got = int(raw)
            if got != n:
                fail(errors, f"{rel} 写「共 {got} 项」，AI_WORK_GUIDE 阅读顺序实际 {n} 行"
                             f"（这一处原先没有门禁，改错也不会报）")

    if not declared_any:
        print(f"  ✅ 各主手册均未重复声明项数（事实源 {n} 行）")
    elif not [e for e in errors if "阅读顺序实际" in e]:
        print(f"  ✅ 所有声明处均 = {n} 项")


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
    print("[5] 台账叙述中的数字（禁止残留已订正的错误值）")

    # (相对路径, 错误串, 正确值说明)
    BANNED = [
        ("docs/dev/TASKS.md", "54/41 → 55/42", "任务数应为 57/43（T-228 订正）"),
        ("docs/dev/TASKS.md", "58/49 → 57/48", "交付条目经核对维持 58/49，未变更（T-228 订正）"),
        ("docs/DIRECTIVES.md", "→ **55 / 42**", "任务数应为 57 / 43（T-228 订正）"),
        ("docs/DIRECTIVES.md", "→ **57 / 48**", "交付条目维持 58 / 49，未变更（T-228 订正）"),
        # REQ-226-doc-fact-drift.md 两条已于 2026-12-15（T-299）随「已交付需求单清理」移除：
        # 该需求单记录的是 T-226 的当次漂移订正，任务已交付、内容并入 TASKS 的验收列，
        # 文件本身按「已交付即删、只留功能记录」的原则删除。检查对象不存在，
        # 保留条目只会让本检查永远 FAIL——**判据针对的对象消失后，判据必须同步下线**。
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
        "docs/test/TESTING.md", "AI_WORK_GUIDE.md",
    ]
    missing = [r for r in required if not os.path.isfile(os.path.join(root, r))]
    if missing:
        print("❌ 缺少事实源文件，无法校验：")
        for m in missing:
            print(f"   - {m}")
        return 2

    errors = []
    for fn in (check_tasks, check_cpp_files, check_scale_numbers,
               check_delivery, check_version, check_pool_count,
               check_read_order, check_ledger_prose):
        fn(root, errors)

    print()
    if errors:
        print(f"❌ 发现 {len(errors)} 处文档与实况不符：")
        for e in errors:
            print(f"   - {e}")
        print("\n提示：这些都是「散文里写的数字/清单」，改代码或加任务后必须同步；")
        print("      不要再靠肉眼核对——本脚本就是为此存在的（D-27）。")
        return 1
    print("✅ 文档事实校验通过：任务数、代码规模、交付条目、阅读项数、台账叙述均与实况一致")
    return 0


if __name__ == "__main__":
    sys.exit(main())
