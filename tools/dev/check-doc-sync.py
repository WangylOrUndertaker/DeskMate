#!/usr/bin/env python3
"""关联文档同步检查：防止"改了一处、漏了关联处"（铁律 17）。

检查八类联动：
  1. 断言编号一致性 —— selftest.ps1 的断言范围、TESTING.md 断言表、README 当前状态、
     WORKFLOW / PROCESS-CHECKLIST 门禁，对"最后一个断言编号"的描述必须一致。
     以 TESTING.md 断言表中的最大编号为事实源。
  2. 目录树完整性 —— 项目根目录下的每个一级目录（含 docs/ 的二级目录）都必须出现在
     README 的目录结构树里。
  3. 文档地图链接有效性 —— README / PROCESS-CHECKLIST 文档地图、AI_WORK_GUIDE 阅读顺序
     中引用的相对路径必须真实存在。
  4. 提交门禁启用状态 —— core.hooksPath 必须指向 tools/dev/hooks（铁律 18）。
  5. 任务可追溯性 —— 已评审/开发中/已交付任务的来源列必须能追溯到真实存在的
     D-xx 指令登记或 REQ-xxx 需求单（铁律 8 + 铁律 2）。D-20 流程违规的直接整改。
  6. 文档事实一致性 —— 散文里写的"可核对数字"（任务数、C++ 文件数、交付条目数、
     阅读文档项数）与右键菜单项，必须与代码/台账实况一致（D-27）。实现委托给
     check-doc-facts.py，这里只做调用与结果汇总，保持单一实现。
  7. 孤儿文档（D-45）—— docs/ 下每个 md 必须至少被一份主手册（README / DIRECTIVES /
     AI_WORK_GUIDE / PROCESS-CHECKLIST）链接引用，否则 FAIL。requirements/ 与
     handoff/ 由台账索引，豁免。这一项是**反向**校验：第 3 项只查"地图里写的目标
     是否存在"，查不出"新文档压根没进地图"。

用法：python tools/dev/check-doc-sync.py [项目根目录]
退出码：0 = 通过；1 = 有失同步项。
"""
import os
import re
import subprocess
import sys

# 同目录工具：未知参数直接报错，不再静默当路径用（T-266 / D-48）
import _cliargs

# 这些目录是构建产物 / 版本控制内部目录，不属于"项目结构"，不要求出现在 README 目录树
IGNORED_DIRS = {".git", ".workbuddy", "build-ninja", "build-debug", "build-vs", "__pycache__"}
ASSERT_RANGE_RE = re.compile(r"foreach\s*\(\s*\$e\s+in\s+1\.\.(\d+|\$MaxAssertion)\s*\)")
# selftest.ps1 的断言上界单点真源（T-967 加）：
# 原先 27 这个数字在 ps1 里散落 6 处（foreach 范围、-Only 越界判定、3 条注释、
# 通过提示），每补一批断言就要全改一遍，漏一处就出现「E30 跑了但 -Only E30 被判越界」
# 这种自相矛盾。现改为 $MaxAssertion 一处定义、其余引用。
# 门禁仍做**数值**校验（把变量解析成数字再比对），不是"看到变量就放行"——
# 否则改错 $MaxAssertion 反而没人管。
MAX_ASSERTION_VAR_RE = re.compile(r"^\$MaxAssertion\s*=\s*(\d+)", re.M)
E_RANGE_RE = re.compile(r"E1~E(\d+)")
MAX_E_IN_TESTING_RE = re.compile(r"^\|\s*E(\d+)\b", re.M)
# 断言编号引用：`E<数字>`，但前后都不能紧贴字母/数字/下划线。
# 加边界的原因（T-296 真抓到）：DELIVERY.md 里写 CRT 库名 `VCRUNTIME140D`，
# 不设边界时 `E140` 会被抠出来当成"引用了不存在的 E140"——文档明明没错，
# 是判据在**任意位置**找 `E\d+`。同理 `0xFFFFFFFF`（含 `E` 的十六进制）
# 后续若跟数字也会中招。断言引用在文档里永远是独立 token（`E13`、`E1~E20`、
# `E6/E8`），两侧必是空格/标点/行首行尾，因此加 \b 式边界不会漏报真的引用。
# T-917 修：`U+E900`（Unicode 码点）也会被当成断言引用。
# 上面的 \b 边界挡不住它——码点写法是 `U+` 加十六进制，`E900` 前面是 `+`，
# 不在 [A-Za-z0-9_] 里，边界成立。而图标字体正好用 E900~E917 这一段，
# 于是 T-917 登记后门禁报"引用了不存在的 E900、E917"——**文档没错，判据错了**。
# 显式排除 `U+` 前缀（码点的标准写法，没有别的语境会用到）。
# 不能改用"编号范围"之类的宽松判据：那会同时放过真的写错（E999）。
E_REF_RE = re.compile(r"(?<![A-Za-z0-9_])(?<!U\+)E(\d+)(?![A-Za-z0-9_])")
E_SPAN_RE = re.compile(r"(?<![A-Za-z0-9_])(?<!U\+)E(\d+)\s*([~～-])\s*E(\d+)(?![A-Za-z0-9_])")
LINK_RE = re.compile(r"\[[^\]]+\]\(([^)]+)\)")
# 阅读顺序表的行：`| 序号 | [文档](链接) | 读什么 |`
# 序号允许 `5` / `5b` / `5c` / `4b` 这类形式（2026-12-13 修：原先只认 `\d+b?`，
# 我加了 `5c` 那行后它被**静默跳过**——计数从 12 变 11，却不报任何错。
# "不匹配"和"不存在"长得一样，是 D-44 的老问题：门禁的匹配范围必须宽到
# 不可能因为格式微调就漏行，宽到"漏了"只可能是真的没写。）
READ_ORDER_RE = re.compile(r"^\|\s*\d+[a-z]?\s*\|\s*\[([^\]]+)\]\(([^)]+)\)", re.M)


def split_md_row(line):
    """按 Markdown 语义拆分表格行：`\\|` 是转义竖线，不是列分隔符。

    T-288 修：追溯检查原本直接 `line.split("|")`，而 T-288 的描述里有
    ``banner.isEmpty() \\|\\| 条件``（一段 C++ 代码）——两个转义竖线被当成
    两个列分隔符，于是**后面的所有列整体错位**：状态列读到描述里、
    来源列读到描述里的一句中文，报出「来源列 = '条件`，QML 没建好时…'」
    这种看不懂的错误。

    这个坑之前一直没暴露，是因为 T-288 当时状态是「开发中（步骤 1/3）」，
    不在 STRICT_STATUS 里，整行被跳过。**判据没覆盖到的格式错误，
    等于没有检查。**

    check-doc-facts.py 里早已有同样语义的 split_md_row（T-237 的
    `conv-set-api <baseUrl>\\|<model>\\|<key>` 踩过），同一份文件两套切法
    必然对不上——所以这里是**复制而不是重写**，两边行为必须一致。
    不去 import 它：check-doc-facts 有 argparse 副作用，import 会抢当前
    进程的命令行参数。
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

# [7] 反向校验用：doc 目录下哪些子目录由台账索引、不要求在文档地图里逐条登记
#   requirements/ —— 需求单，由 TASKS.md 的来源列（REQ-xxx）索引
#   handoff/      —— 交接书，由 TASKS.md / DIRECTIVES.md 按任务号索引
#   tasks/        —— 任务卡，由 TASKS.md 按任务号索引（T-962/D-83 强制生成，
#                    每任务一张，不需在主手册逐条链接——同需求单/交接书逻辑）
DOC_INDEXED_BY_LEDGER = {"requirements", "handoff", "tasks", "archive"}

# 主手册 = "AI 只读这几份就知道该干什么"的那几份。新增 md 必须至少被其中一个链接引用，
# 否则下一个接手的 AI 不会知道它存在（T-252：UI-DESIGN-SPEC.md 就漏在这条上）。
#   DIRECTIVES.md 也在内——它是阅读顺序第 1 项，指令条目里的 `关联` 字段
#   指向的文档算合法引入（D-01~D-72 的落地文档即如此），不该算孤儿。
MAIN_HANDBOOKS = ("README.md", "docs/DIRECTIVES.md",
                  "AI_WORK_GUIDE.md", "docs/dev/PROCESS-CHECKLIST.md")


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def git_query(root, *args):
    """执行 git 查询，返回 stdout（去除首尾空白）；命令失败时返回 None。"""
    import subprocess
    try:
        r = subprocess.run(["git", "-C", root, *args], capture_output=True, text=True, encoding="utf-8")
    except OSError:
        return None
    return r.stdout.strip() if r.returncode == 0 else None


def fail(errors, msg):
    errors.append(msg)
    print(f"  ❌ {msg}")


def _assertion_registry():
    """加载断言注册表（D-89 唯一事实源）。"""
    import importlib.util
    p = os.path.join(os.path.dirname(os.path.abspath(__file__)), "assertion_registry.py")
    spec = importlib.util.spec_from_file_location("assertion_registry", p)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def max_assertion_in_testing(text):
    """TESTING.md 断言表里的最大 E 编号 = 当前断言总数。"""
    nums = [int(m) for m in MAX_E_IN_TESTING_RE.findall(text)]
    return max(nums) if nums else 0


def missing_assertions_in_testing(text):
    """TESTING.md 断言表里**漏登的活跃断言**（D-89 改注册表驱动）。

    原判据是"编号必须 1..max 连续"。D-89 起改为：
      **活跃断言（注册表 active）必须全部在 TESTING 表里登记**；
      已退役编号（注册表 RETIRED）允许留空档——解除"删一条要同步 ~12 份文档"的绑架。

    仍保留"每一条都在"的精神（D-44 总数对≠每条都在）：只是"每条"的范围
    从"1..max 连续整数"改为"注册表里的活跃断言"。漏登活跃断言照样 FAIL。
    """
    reg = _assertion_registry()
    have = {int(m) for m in MAX_E_IN_TESTING_RE.findall(text)}
    return [n for n in reg.active() if n not in have]


def check_assertion_numbers(root, errors):
    print("[1] 断言编号一致性（D-89 注册表驱动）")
    testing = os.path.join(root, "docs", "test", "TESTING.md")
    if not os.path.isfile(testing):
        fail(errors, "缺少 docs/test/TESTING.md，无法确定断言事实源")
        return
    reg = _assertion_registry()
    expected = max_assertion_in_testing(read(testing))
    print(f"  事实源：注册表活跃断言 {len(reg.active())} 条（最大 E{reg.max_active()}）；"
          f"TESTING 表最大编号 E{expected}")

    # D-89：活跃断言必须全部登记；退役编号允许留空档（解除连续性绑架）。
    missing = missing_assertions_in_testing(read(testing))
    if missing:
        fail(errors, "TESTING.md 断言表漏登活跃断言：" +
                     "、".join(f"E{n}" for n in missing) +
                     "——注册表里是活跃断言但表里没登记，"
                     "后人读表会以为这些断言不存在（实测 E18 曾漏登）")
    else:
        print(f"  ✅ 活跃断言全部登记（{len(reg.active())} 条；退役空档合法）")

    # 注册表 ↔ C++ kCore 对账：A 档核心契约两侧必须一致（防 C++ 执行副本漂移）。
    selftest_cpp = os.path.join(root, "app", "selftest.cpp")
    if os.path.isfile(selftest_cpp):
        cpp = read(selftest_cpp)
        m = re.search(r"kCore\s*=\s*\{([^}]*)\}", cpp)
        if m:
            cpp_core = {int(x) for x in re.findall(r"\d+", m.group(1))}
            if cpp_core != set(reg.CORE):
                fail(errors, "C++ kCore 与注册表 CORE 不一致："
                             f"C++={sorted(cpp_core)} 注册表={sorted(reg.CORE)}")
            else:
                print(f"  ✅ C++ kCore 与注册表 CORE 一致（{len(cpp_core)} 条）")

    # 退役登记对账：注册表 RETIRED 的编号必须在 TESTING「退役登记表」小节里有表格行。
    # 判据只认退役表内的 `| E<n> |` 行——不扫全文，避免散文里提到 E3 就误判已登记。
    if reg.RETIRED:
        ttext = read(testing)
        sec = re.search(r"\*\*退役登记表\*\*[^\n]*\n(.*?)(?=\n\*\*|\n##|\Z)", ttext, re.S)
        retired_rows = set()
        if sec:
            retired_rows = {int(m) for m in re.findall(r"^\|\s*E(\d+)\s*\|", sec.group(1), re.M)}
        for n in reg.RETIRED:
            if n not in retired_rows:
                fail(errors, f"注册表标退役 E{n}，但 TESTING 退役登记表无对应表格行")

    # T-959 / D-83：从 search（只查第一个匹配）改 finditer（查**全部**匹配）。
    # 原 bug：GUIDE L56 写 E1~E27 对了就放行，L123 的 E1~E25、L288 的 E1~E24
    # 两处旧值永远查不到——「第一个对 ≠ 处处对」。这正是状态不一致反复出现的根因之一。
    #
    # 判据：每个文件里**所有** E1~En 的上界 n 必须 == expected，否则 FAIL。
    # 两类豁免（避免误报）：
    #   · 子范围：E1~E5 这种 n < expected 且是「分组列举」的一部分（同行还有其它 E#~E#），
    #     不是「全量上界」声明——只校验等于全量上界意图的匹配。判据：n >= 某个阈值才当全量声明。
    #     更稳妥：只把 n == expected 或 n 是「曾经的全量上界」（>=20，历史最大宠物期28）当校验对象；
    #     子范围（n<20）一律豁免——它们是分组列举，不是全量声明。
    #   · 历史叙述行：含「原/曾/T-xxx 补/→/步骤/原来/历史」等标记的行豁免（讲过去不算现行口径）。
    # selftest.ps1 的 foreach 范围（ASSERT_RANGE_RE）是机器判据，单独全量校验（无豁免）。
    # 历史叙述标记：讲过去的行豁免。注意不能用裸「→」（现行流程也用箭头，
    # 会误豁免 GUIDE L288 那种「构建 → --selftest → E1~E24」的现行口径残留）。
    _HIST = ("原来", "原 E", "曾", "历史", "步骤 3", "补 E2", "→ E1~E20",
             "E1~E28 →", "T-288 步骤", "原 28 条")
    _FULL_FLOOR = 20   # 全量上界声明的下限：宠物期最大28、现行27，子范围都<20

    def scan_full_ranges(text):
        """返回 [(行号, n, 行内容)]，只取「全量上界声明」（n>=20 且非历史叙述行）。
        DELIVERY 变更记录行（| 2026- 日期开头）整行豁免——那是历史台账。"""
        out = []
        for ln, line in enumerate(text.split("\n"), 1):
            if re.match(r"\|\s*20\d\d-", line):
                continue   # 变更记录历史行
            if any(mk in line for mk in _HIST):
                continue
            for m in E_RANGE_RE.finditer(line):
                n = int(m.group(1))
                if n >= _FULL_FLOOR:
                    out.append((ln, n, line.strip()[:70]))
        return out

    checks = [
        ("README.md", "README 当前状态"),
        ("docs/dev/WORKFLOW.md", "WORKFLOW 门禁"),
        ("AI_WORK_GUIDE.md", "AI_WORK_GUIDE 自验表"),
        ("docs/dev/PROCESS-CHECKLIST.md", "PROCESS-CHECKLIST 责任矩阵"),
        ("docs/test/DELIVERY.md", "DELIVERY 范围声明"),
    ]
    for rel, label in checks:
        path = os.path.join(root, rel)
        if not os.path.isfile(path):
            fail(errors, f"{label}：文件不存在 {rel}")
            continue
        ranges = scan_full_ranges(read(path))
        if not ranges:
            fail(errors, f"{label}：未找到断言范围描述（应写 E1~E{expected}）")
            continue
        bad = [(ln, n, s) for ln, n, s in ranges if n != expected]
        if bad:
            for ln, n, s in bad:
                fail(errors, f"{label} L{ln}：写 E1~E{n}，应为 E1~E{expected}（{s}）")
        else:
            print(f"  ✅ {label} 全部 {len(ranges)} 处范围 = E{expected}")

    # selftest.ps1：D-89 起断言范围由注册表驱动（$MaxAssertion = registry max）。
    # 校验它确实读注册表（而非写死数字），且注释里的全量上界声明 == expected。
    sp_path = os.path.join(root, "tools", "dev", "selftest.ps1")
    if os.path.isfile(sp_path):
        sp_text = read(sp_path)
        if "assertion_registry.py" not in sp_text:
            fail(errors, "selftest.ps1：未读断言注册表（D-89 要求范围由注册表驱动，不写死）")
        elif "$MaxAssertion = [int](Get-Registry 'max'" not in sp_text:
            fail(errors, "selftest.ps1：$MaxAssertion 未取自注册表 max（D-89）")
        else:
            print(f"  ✅ selftest.ps1 断言范围由注册表驱动（max=E{expected}）")
        # ps1 注释里的全量上界声明也查（历史叙述豁免）
        ps_bad = [(ln, n, s) for ln, n, s in scan_full_ranges(sp_text) if n != expected]
        for ln, n, s in ps_bad:
            fail(errors, f"selftest.ps1 L{ln}：注释写 E1~E{n}，应为 E1~E{expected}（{s}）")

    # ---- [1b] 单条编号必须存在（T-292 新增）--------------------------------
    # 上面验的是"范围上界对不对"。但范围对不代表**引用的那个编号存在**——
    # 实测 J 组引用 E25（当前只到 E20）、I 组引用 E21/E22，全部不存在；
    # 而 J1 写 E13 指向"完成后从列表移除"、J11 写 E18 指向"到点弹提醒"，
    # 编号存在但**含义完全无关**。后一种更危险：看起来有据可查。
    #
    # 这里能机械判定的是前者（编号是否存在）。"含义是否相符"仍需人读，
    # 但把"编号存在性"变成门禁，至少不会再出现指向虚空的情况。
    #
    # 判据：DELIVERY.md 里每个 `E<n>`（含 ~ 区间的两端）都必须 <= expected。
    # 区间写法 "E1~E20" 会被拆成 1 和 20 两个端点分别校验。
    #
    # T-296 修正：编号两侧必须无字母/数字（见 E_REF_RE 注释）。原来用裸
    # `E(\d+)`，把 CRT 库名 `VCRUNTIME140D` 里的 `E140` 当成了断言引用，
    # 报出一个根本不存在的 "E140"——**门禁误报比漏报更消耗信任**，
    # 因为它要求人去改一段本来正确的文档。
    delivery = os.path.join(root, "docs", "test", "DELIVERY.md")
    if os.path.isfile(delivery):
        body = read(delivery)
        # 先吃掉 "E1~E20" 这类区间，避免把端点当独立引用重复报错
        spans = E_SPAN_RE.findall(body)
        body_wo_spans = E_SPAN_RE.sub(" ", body)
        refs = {int(n) for n in E_REF_RE.findall(body_wo_spans)}
        for lo, _sep, hi in spans:
            refs.add(int(lo)); refs.add(int(hi))
        bad = sorted(n for n in refs if n > expected)
        if bad:
            fail(errors, "DELIVERY.md 引用了不存在的断言编号：" +
                         "、".join(f"E{n}" for n in bad) +
                         f"（当前只到 E{expected}，见 TESTING.md）" +
                         "——引用了不存在的编号，验证方按它去跑会找不到任何东西")
        else:
            print(f"  ✅ DELIVERY.md 引用的编号全部存在（最大 E{max(refs) if refs else 0}）")

    # T-950 / B7：TESTING 散文与 DIRECTIVES 现行约束速查的「范围上界」也纳入校验。
    # 原来只验 selftest/README/WORKFLOW/GUIDE 的范围，TESTING 散文里残留的 E1~E24
    # （现行 E27）没人拦——正是 R8 指出的「校验范围未扩到散文」。
    # 注意：DIRECTIVES 历史条目里的 E1~E20/E1~E16 是**历史叙述**（合理保留），
    # 只校验「## 三、现行约束速查」段的现行口径，不碰历史条目。
    testing_prose = read(testing)
    # 逐行取范围，排除历史叙述行（「原 E1~E28」「重写为 E1~E20」这类讲过去的句子，
    # 合理保留）。现行口径行（通过标准/必须全部 PASS/输出示例）必须是 expected。
    tp_ranges = set()
    for line in testing_prose.split("\n"):
        if re.search(r"原 E1~|重写为|宠物删除后|原来的|历史", line):
            continue   # 历史叙述，不校验
        for m in E_RANGE_RE.finditer(line):
            tp_ranges.add(int(m.group(1)))
    if tp_ranges and max(tp_ranges) != expected:
        fail(errors, f"TESTING.md 散文断言范围最大 E{max(tp_ranges)}，应为 E{expected}（现行口径残留旧值）")
    else:
        print(f"  ✅ TESTING.md 散文范围上界 = E{expected}")

    directives = os.path.join(root, "docs", "DIRECTIVES.md")
    if os.path.isfile(directives):
        dbody = read(directives)
        sec_start = dbody.find("## 三、现行约束速查")
        sec_end = dbody.find("\n## ", sec_start + 10) if sec_start >= 0 else -1
        sec = dbody[sec_start:sec_end] if sec_start >= 0 and sec_end > sec_start else ""
        d_ranges = {int(m.group(1)) for m in E_RANGE_RE.finditer(sec)}
        if d_ranges and max(d_ranges) != expected:
            fail(errors, f"DIRECTIVES 现行约束速查断言范围最大 E{max(d_ranges)}，应为 E{expected}")
        else:
            print(f"  ✅ DIRECTIVES 现行速查范围上界 = E{expected}")

    # PROCESS-CHECKLIST 用 "E1~E11" 且出现在两处（责任矩阵 + 自检表）
    pc = os.path.join(root, "docs", "dev", "PROCESS-CHECKLIST.md")
    if os.path.isfile(pc):
        found = {int(m.group(1)) for m in E_RANGE_RE.finditer(read(pc))}
        if not found:
            fail(errors, "PROCESS-CHECKLIST：未找到断言范围描述")
        elif found != {expected}:
            fail(errors, f"PROCESS-CHECKLIST：断言范围出现多种/过期值 {sorted(found)}，应统一为 E{expected}")
        else:
            print(f"  ✅ PROCESS-CHECKLIST 全部 = {expected}")

    # TASKS.md 同样是**声称"哪条断言覆盖了这件事"**的台账，此前完全没被校验。
    # 2026-12-15 实测查出 6 处越界引用（E21 / E22 / E25 / E26 / E27 / E28），
    # 而 `app/main.cpp` 里只到 E20——写成 E28 的那几条，验证方按编号去找会**什么都找不到**。
    # 这类错的危害与上面 DELIVERY 那段完全相同：编号看起来具体、可查，
    # 于是"有自动化证据"这个结论就是假的。
    #
    # 为什么之前漏了：只校验 DELIVERY 时想的是"交付清单里会引用断言"，
    # 而 TASKS 的验收列其实引用得更密（120 条里大半都写 E<n>）。
    # **判据没有覆盖到的格式错误，等于没有检查**——本次把台账一并纳入。
    tasks = os.path.join(root, "docs", "dev", "TASKS.md")
    if os.path.isfile(tasks):
        body = read(tasks)
        spans = E_SPAN_RE.findall(body)
        body_wo_spans = E_SPAN_RE.sub(" ", body)
        refs = {int(n) for n in E_REF_RE.findall(body_wo_spans)}
        for lo, _sep, hi in spans:
            refs.add(int(lo)); refs.add(int(hi))
        bad = sorted(n for n in refs if n > expected)
        if bad:
            fail(errors, "TASKS.md 引用了不存在的断言编号：" +
                         "、".join(f"E{n}" for n in bad) +
                         f"（当前只到 E{expected}，见 TESTING.md）")
        else:
            print(f"  ✅ TASKS.md 引用的编号全部存在（最大 E{max(refs) if refs else 0}）")


def scan_dirs(root):
    """返回应出现在 README 目录树里的目录集合（相对路径，正斜杠）。"""
    result = set()
    for name in sorted(os.listdir(root)):
        if name in IGNORED_DIRS or name.startswith("."):
            continue
        full = os.path.join(root, name)
        if os.path.isdir(full):
            result.add(name)
    # docs/ 的二级目录也要求出现（dev / test / todo）
    docs = os.path.join(root, "docs")
    if os.path.isdir(docs):
        for name in sorted(os.listdir(docs)):
            if os.path.isdir(os.path.join(docs, name)):
                result.add(f"docs/{name}")
    return result


def check_dir_tree(root, errors):
    print("[2] 目录树完整性（README 目录结构）")
    readme = os.path.join(root, "README.md")
    if not os.path.isfile(readme):
        fail(errors, "README.md 不存在")
        return
    text = read(readme)
    tree_match = re.search(r"## 目录结构.*?```.*?\n(.*?)```", text, re.S)
    if not tree_match:
        fail(errors, "README.md 未找到'## 目录结构'代码块")
        return
    tree = tree_match.group(1)
    for d in scan_dirs(root):
        base = d.split("/")[-1]
        if f"{base}/" not in tree:
            fail(errors, f"README 目录树缺少 {d}/")
        else:
            print(f"  ✅ {d}/")


def check_links_in(text, rel_label, base_dir, errors):
    for target in LINK_RE.findall(text):
        if target.startswith(("http://", "https://", "mailto:", "#")):
            continue
        target = target.split("#", 1)[0]
        if not target:
            continue
        full = os.path.normpath(os.path.join(base_dir, target))
        if not os.path.exists(full):
            fail(errors, f"{rel_label}：链接目标不存在 → {target}")


def check_doc_map_links(root, errors):
    print("[3] 文档地图 / 阅读顺序链接有效性")
    targets = [
        ("README.md", "README 文档地图"),
        ("docs/dev/PROCESS-CHECKLIST.md", "PROCESS-CHECKLIST 文档地图"),
        ("AI_WORK_GUIDE.md", "AI_WORK_GUIDE 阅读顺序"),
    ]
    for rel, label in targets:
        path = os.path.join(root, rel)
        if not os.path.isfile(path):
            fail(errors, f"{label}：文件不存在 {rel}")
            continue
        text = read(path)
        base_dir = os.path.dirname(path)
        if "阅读顺序" in label:
            # 只校验阅读顺序表格里的行
            rows = READ_ORDER_RE.findall(text)
            if not rows:
                fail(errors, f"{label}：未解析到阅读顺序表格行")
            for _, target in rows:
                t = target.split("#", 1)[0]
                full = os.path.normpath(os.path.join(base_dir, t))
                if not os.path.exists(full):
                    fail(errors, f"{label}：链接目标不存在 → {target}")
            if rows:
                print(f"  ✅ {label}（{len(rows)} 行）")
        else:
            before = len(errors)
            check_links_in(text, label, base_dir, errors)
            if len(errors) == before:
                print(f"  ✅ {label}")

    # [3b] 核心文档的**全部**相对链接（2026-12-14 补）
    # 上面只查 3 份"文档地图"，其余文档里的链接断了没人知道。
    # 用户这次的要求是"AI 顺着这份文档能了解整个项目"——**走不通就等于没有**。
    # 实测抓到 WORKFLOW.md 指向 `AI_WORK_GUIDE.md`（入口搬到根目录后失效），
    # 而 [3] 完全不覆盖它：因为工作流文档不是"文档地图"。
    CORE = ("AI_WORK_GUIDE.md", "README.md",
            "docs/dev/WORKFLOW.md", "docs/dev/PROCESS-CHECKLIST.md",
            "docs/dev/SCRIPTS.md", "docs/dev/ARCHITECTURE.md")
    broken = 0
    for rel in CORE:
        path = os.path.join(root, rel)
        if not os.path.isfile(path):
            continue
        text = read(path)
        base_dir = os.path.dirname(path)
        before = len(errors)
        check_links_in(text, f"{rel}（全部链接）", base_dir, errors)
        broken += len(errors) - before
    if broken == 0:
        print(f"  ✅ 核心文档 {len(CORE)} 份的全部相对链接可达")


def check_hook_enabled(root, errors):
    """[4] 提交门禁自身必须处于启用状态。

    规则"写在文档里但不执行"是本项目出现过的真实问题（D-15）。
    门禁脚本本身入库在 tools/dev/hooks/，但 git 只认 core.hooksPath 配置——
    该配置不在版本库里，clone / 重装 / 手动改动后就会失效。这里主动校验，
    selftest.ps1 发现未启用时会自动重新启用。
    """
    print("[4] 提交门禁启用状态（铁律 18）")
    hook = os.path.join(root, "tools", "dev", "hooks", "pre-commit")
    if not os.path.isfile(hook):
        fail(errors, "tools/dev/hooks/pre-commit 不存在——提交门禁脚本丢失")
        return
    git_dir = git_query(root, "rev-parse", "--git-dir")
    if git_dir is None:
        print("  ⚠ 非 git 仓库，跳过门禁启用检查")
        return
    hooks_path = git_query(root, "config", "--get", "core.hooksPath")
    if hooks_path is None:
        hooks_path = ""
    if hooks_path.replace("\\", "/").rstrip("/") != "tools/dev/hooks":
        fail(errors, f"core.hooksPath = '{hooks_path or '(未设置)'}'，提交门禁未启用；"
                     f"执行 git config core.hooksPath tools/dev/hooks 或运行 selftest.ps1 自动修复")
    else:
        print("  ✅ core.hooksPath = tools/dev/hooks")


def check_task_traceability(root, errors):
    """[5] 任务可追溯性（铁律 8「指令必须登记」+ 铁律 2「需求单一事实源」）。

    这是 D-20 流程违规的直接整改：本轮 T-210~T-216 的来源列写成了自由文本
    "用户要求 2026-12-10"，导致"每条已交付任务都能追溯到一条指令登记"
    这个约束形同建议——没有 D 编号就无从自动校验。

    规则：
      - 状态为「已交付」/「开发中」/「已评审」的任务，来源列必须是 D-xx、REQ-xxx
        或明确的 "AI 建议"（AI 自主发现的任务不对应用户指令，无需 D 编号）；
      - 引用的 D-xx 必须在 docs/DIRECTIVES.md 中真实存在；
      - 引用的 REQ-xxx 必须有对应的需求单文件。

    抓的是 D-20 那类情况：来源写成"用户要求 2026-12-10"这种自由文本，
    看起来有来源、实则无法追溯，等价于没登记指令。
    """
    print("[5] 任务可追溯性（指令登记 / 需求单，铁律 8）")
    tasks_path = os.path.join(root, "docs", "dev", "TASKS.md")
    directives_path = os.path.join(root, "docs", "DIRECTIVES.md")
    req_dir = os.path.join(root, "docs", "dev", "requirements")
    for p, label in ((tasks_path, "TASKS.md"), (directives_path, "DIRECTIVES.md")):
        if not os.path.isfile(p):
            fail(errors, f"{label} 不存在，无法校验任务可追溯性")
            return

    d_ids = {m.group(1) for m in re.finditer(r"^###\s+(D-\d+)", read(directives_path), re.M)}
    req_files = set()
    if os.path.isdir(req_dir):
        req_files = {f.split("-")[1] for f in os.listdir(req_dir)
                     if re.match(r"REQ-\d+-", f)}  # 取数字段：REQ-210-xxx.md → 210

    # 已交付/开发中/已评审 必须可追溯
    STRICT_STATUS = {"已交付", "开发中", "已评审"}
    strict_checked = 0
    # T-926：先收集**全部**已分配的任务号，供后面校验"依赖列引用的任务是否真实存在"。
    # 历史缺口：本函数只校验来源列的 D-xx / REQ-xx，**从不校验依赖列**，
    # 于是 T-215 依赖 T-304、P2 统计行提到 T-301 这类悬空引用长期存在且门禁全绿
    # （两个编号在表里根本没有对应行）。外部 AI 读 AI_WORK_GUIDE 时发现的（清单第 8 条）。
    all_tids = {m.group(1) for m in re.finditer(r"^\|\s*(T-\d+)\s*\|",
                                                read(tasks_path), re.M)}
    dangling_deps = 0
    for line in read(tasks_path).split("\n"):
        if not line.startswith("| T-"):
            continue
        parts = split_md_row(line)
        if len(parts) < 9:
            continue   # 列数不足已在下面报错，这里不重复
        tid, deps = parts[0], parts[7]
        for ref in re.findall(r"T-\d+", deps):
            if ref not in all_tids:
                fail(errors, f"TASKS.md {tid} 的依赖列引用了 {ref}，但任务表中没有该任务"
                             f"（悬空引用：接手方会去查一个不存在的任务）")
                dangling_deps += 1
    if dangling_deps == 0 and all_tids:
        print(f"  ✅ 依赖列引用全部指向真实任务（共 {len(all_tids)} 个已分配任务号）")
    for line in read(tasks_path).split("\n"):
        if not line.startswith("| T-"):
            continue
        # 用 split_md_row 而非 line.split("|")：描述里合法地含有转义竖线，
        # 裸切会让后面的列整体错位（详见该函数注释）。列数不足时报错而不是
        # continue —— 静默跳过的行等于没检查，而"没检查"和"检查通过"
        # 在输出上长得一模一样（D-44 老问题）。
        parts = split_md_row(line)
        if len(parts) < 9:
            fail(errors, f"TASKS.md {parts[0] if parts else '?'} 表格列数不足"
                         f"（{len(parts)} 列，至少 9 列：任务号/名称/类型/优先级/层/状态/"
                         f"描述/依赖/来源），无法校验可追溯性")
            continue
        tid, status, source = parts[0], parts[5], parts[8]
        d_refs = re.findall(r"D-\d+", source)
        req_refs = re.findall(r"REQ-(\d+)", source)
        if status in STRICT_STATUS:
            strict_checked += 1
            # "AI 建议" 是合法来源：AI 自主发现的任务不对应任何用户指令
            if not d_refs and not req_refs and "AI 建议" not in source:
                fail(errors, f"TASKS.md {tid}（{status}）来源列 = '{source}'，"
                             f"必须能追溯到 D-xx 指令登记、REQ-xxx 需求单，或明确写「AI 建议」（铁律 8）")
                continue
        for d in d_refs:
            if d not in d_ids:
                fail(errors, f"TASKS.md {tid} 引用了 {d}，但 DIRECTIVES.md 中没有该条目")
        for r in req_refs:
            if r not in req_files:
                fail(errors, f"TASKS.md {tid} 引用了 REQ-{r}，但 docs/dev/requirements/ 下没有对应需求单")
    print(f"  ✅ {strict_checked} 条已评审/开发中/已交付任务均有 D-xx 或 REQ 追溯")
    print(f"     指令登记 {len(d_ids)} 条，需求单 {len(req_files)} 份")



def check_doc_facts(root, errors):
    """[6] 文档事实一致性：把散文里的数字交给 check-doc-facts.py 校验（D-27）。

    单独成脚本而不是写在这里，是因为它需要"实扫代码 / 解析 PetMenu.qml"，
    与本文的"文档互链校验"是两类职责；这里只负责调用，避免两处各写一份口径。
    """
    print("[6] 文档事实一致性（数字与菜单项，D-27）")
    script = os.path.join(root, "tools", "dev", "check-doc-facts.py")
    if not os.path.isfile(script):
        fail(errors, "tools/dev/check-doc-facts.py 不存在——文档事实校验脚本丢失")
        return
    try:
        r = subprocess.run([sys.executable, script, root],
                           capture_output=True, text=True, encoding="utf-8", errors="replace")
    except OSError as e:
        fail(errors, f"无法执行 check-doc-facts.py：{e}")
        return
    if r.returncode == 0:
        print("  ✅ 任务数 / 代码规模 / 交付条目 / 右键菜单 / 阅读项数 均与实况一致")
        return
    if r.returncode == 2:
        fail(errors, "check-doc-facts.py 无法执行（缺少事实源文件，详见其输出）")
        return
    # returncode == 1：逐条转述具体不一致项，避免用户还要再跑一次才知道错在哪
    for line in (r.stdout or "").split("\n"):
        line = line.strip()
        if line.startswith("- "):
            fail(errors, f"文档事实不符：{line[2:]}")


def check_doc_orphans(root, errors):
    """[7] 反向校验：docs/ 下每个 md 必须被主手册引用（T-252，D-45）。

    为什么需要这一项（真实缺口，不是假想）：
      原来的 [3] 只做**单向**校验——"文档地图里写了的链接，目标是否存在"。
      反过来不查：**新文档不进文档地图，谁也不会发现**。
      活证据就是 `docs/design/UI-DESIGN-SPEC.md` 自己——它是 T-250 产出的
      "唯一视觉事实源"，但全仓引用它的只有 TASKS / DIRECTIVES / 待您处理
      三处**任务台账**，没有任何主手册提到它。后果很具体：AI 读完 40 分钟的
      阅读清单，根本不知道存在这份规范，下次改 UI 又会凭感觉改——正好推翻了
      用户定规范的初衷。

    判据的取舍（为什么不是"所有文档都要进阅读顺序表"）：
      阅读顺序表只有 10 项，而项目有 30+ 个 md。要求全部登记会把表撑爆，
      反而失去"按顺序读"的意义。所以判据定为**"至少被一份主手册链接引用"**：
      README 的目录树 / 文档地图、AI_WORK_GUIDE 的阅读顺序与正文、或
      PROCESS-CHECKLIST 的正文，任一提到即算登记。台账类目录另行豁免。
    """
    print("[7] 孤儿文档（新增 md 必须被主手册引入，D-45）")
    docs_dir = os.path.join(root, "docs")
    if not os.path.isdir(docs_dir):
        fail(errors, "docs/ 目录不存在")
        return

    # 先把三份主手册的正文读出来，拼成一个大字符串供反向匹配
    corpus = ""
    for rel in MAIN_HANDBOOKS:
        path = os.path.join(root, rel)
        if not os.path.isfile(path):
            fail(errors, f"主手册不存在：{rel}")
            continue
        corpus += read(path) + "\n"
    # D-120/T-1002：归档区（docs/archive/）是台账的延伸，由 DIRECTIVES/TASKS 按编号索引。
    # 长指令落地过程迁归档后，其中的文档链接（如 PLAN-D-xx）引用关系仍在，只是载体移到归档。
    # 把归档内容一并纳入 corpus，避免「正文搬归档→主手册失链接→误报孤儿」。
    arc_dir = os.path.join(root, "docs", "archive")
    if os.path.isdir(arc_dir):
        for dirpath, dirnames, filenames in os.walk(arc_dir):
            dirnames[:] = [d for d in dirnames if d not in IGNORED_DIRS]
            for fn in filenames:
                if fn.endswith(".md"):
                    corpus += read(os.path.join(dirpath, fn)) + "\n"
    if not corpus:
        fail(errors, "无法读取任何主手册，孤儿文档检查无法进行")
        return

    def referenced(rel_path_from_root):
        """路径或文件名是否在主手册正文里出现过。

        两种写法都算登记：`docs/design/UI-DESIGN-SPEC.md`（从根算）
        与 `../design/UI-DESIGN-SPEC.md`（从 docs/dev 算）。
        只比文件名会把 `TEMPLATE.md` 这类重名文件误判成"已登记"，故要求带目录。
        """
        rel = rel_path_from_root.replace(os.sep, "/")
        base = rel.split("docs/", 1)[-1]          # design/UI-DESIGN-SPEC.md
        name = base.rsplit("/", 1)[-1]            # UI-DESIGN-SPEC.md
        # 带目录的相对路径（../design/x.md 以 base 结尾即可）
        for line in corpus.split("\n"):
            if base in line and (rel in line or base in line):
                return True
        # 兜底：文件名唯一（全仓只有这一个同名文件）时，提到文件名也算
        if name and full_name_is_unique(root, name) and name in corpus:
            return True
        return False

    orphans = []
    checked = 0
    for dirpath, dirnames, filenames in os.walk(docs_dir):
        dirnames[:] = [d for d in dirnames if d not in IGNORED_DIRS]
        rel_dir = os.path.relpath(dirpath, root).replace(os.sep, "/")
        # 注意：requirements/ 实际在 docs/dev/requirements，所以不能只看路径首段，
        # 要问"路径里有没有台账索引的目录"。第一版写成 sub.split("/")[0] 判断，
        # 结果拿到的是 "dev"，豁免完全没生效，13 份需求单全被报成孤儿。
        parts = rel_dir.split("/")
        if any(p in DOC_INDEXED_BY_LEDGER for p in parts):
            continue           # requirements/ handoff/ 由台账索引
        for fn in sorted(filenames):
            if not fn.endswith(".md"):
                continue
            checked += 1
            rel = f"{rel_dir}/{fn}"
            if not referenced(rel):
                orphans.append(rel)

    if orphans:
        for o in orphans:
            fail(errors, f"孤儿文档（未被主手册（README / DIRECTIVES / AI_WORK_GUIDE / PROCESS-CHECKLIST）引用）：{o}")
        print("     修法：把它加进 AI_WORK_GUIDE §〇 阅读顺序表，或 README 目录结构/文档地图")
    else:
        print(f"  ✅ {checked} 份文档均已被主手册引用（requirements/ 与 handoff/ 由台账索引，已豁免）")


def full_name_is_unique(root, name):
    """全仓是否只有这一个同名 md。避免 TEMPLATE.md / DELIVERY.md 这类重名误判。"""
    hits = 0
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = [d for d in dirnames if d not in IGNORED_DIRS]
        if name in filenames:
            hits += 1
            if hits > 1:
                return False
    return hits == 1


def check_todo_lean(root, errors):
    """[8] `待您处理.md` 必须短，且不许混入开发过程（2026-12-14 用户要求）。

    用户原话：
    > "这个文件目的是处理我需要做的东西，你这个文件里包含了很多开发过程，这个很杂乱，
    >  不需要这么多，你只用写明我需要处理的具体任务，如果是需要同步给我的信息，
    >  你简单些一下，有问题我会问你的，不要将这个文档做的大而全，需要关键和精确"

    这本来就是铁律 16 的原文要求（"不写技术细节……技术性待办仍只在 TASKS.md，
    不得混入该文件"），**是我自己违反了它**。违反的方式很有代表性：
    我把每一轮的"我做了什么、我错在哪、根因是什么"都往里写——那些内容
    对写的人有表达欲，对读的人全是噪音。

    两条机械判据（都能 100% 静态判定，见 D-46）：

    ① **行数上限 60**。超过就说明又开始写过程了。
       （2026-12-14 实际从 222 行降到 31 行。）

    ② **不许出现开发过程标记**。这些词在"告诉用户要做什么"里没有位置，
       但在我"汇报我怎么做的"里必然出现：
       根因 / 教训 / 自测 / 断言 / 门禁 / 编译 / 重构 / 提交号 / T-xxx 编号 /
       "我一开始" / "事后" / "第 N 次"

    为什么用"禁止词"而不是"只允许词"：允许词集合会漏掉合法表达，
    禁止词集合漏掉的是违规（会 PASS 但内容错）。两害相权，宁可漏报不可误报——
    误报会让下一个人去删合法内容，比漏报更糟。行数上限是兜底的。

    例外：`T-xxx` 允许出现在"关联任务"这种括号里？——不允许，一条都不给。
    用户要的是"我该做什么"，任务编号对他没意义；真有需要他会问。
    """
    path = os.path.join(root, "docs", "todo", "待您处理.md")
    if not os.path.isfile(path):
        return
    print("[8] 待您处理.md 是否只写「需要用户做的事」")
    text = read(path)
    lines = text.splitlines()

    LIMIT = 60
    if len(lines) > LIMIT:
        errors.append("待您处理.md 有 %d 行，超过 %d 行上限——"
                      "它只该写「用户要做什么」，开发过程请留在 TASKS/DIRECTIVES"
                      % (len(lines), LIMIT))

    # 只扫正文，跳过代码块（命令示例里可能出现技术词）
    prose, in_code = [], False
    for ln in lines:
        if ln.strip().startswith("```"):
            in_code = not in_code
            continue
        if not in_code:
            prose.append(ln)
    body = "\n".join(prose)

    FORBIDDEN = ("根因", "教训", "自测", "断言", "门禁", "编译", "重构",
                 "提交号", "我一开始", "事后才发现", "第 N 次")
    hits = [w for w in FORBIDDEN if w in body]
    # T-xxx 任务编号：**只查"独立出现"的形式**（如「见 T-265」「T-265 里说了」）。
    #
    # 为什么不能一概禁：截图文件名本身含编号（`T-250-chat-empty.png`），
    # 那是用户要照抄的真实路径，禁掉会删掉有用的东西。
    # 判据是"这个编号是在指代任务，还是文件名的组成部分"——
    # 后面紧跟 `-` 或 `.` 的算文件名，否则算任务引用。
    # （2026-12-14：第一版一概禁，把截图文件名也拦了。误报比漏报更糟——
    #  它会让下一个人去删合法内容。）
    if re.search(r"\bT-\d{3}\b(?![-.])", body):
        hits.append("T-xxx 任务编号")
    if hits:
        errors.append("待您处理.md 混入了开发过程内容：%s"
                      "（该文件只写「用户要做什么」，技术细节在 TASKS.md）"
                      % "、".join(hits))

    if not hits and len(lines) <= LIMIT:
        print("  ✅ 精简（%d 行），无开发过程内容" % len(lines))


def check_pending_has_user_item(root, errors):
    """[12] 「待确认」任务必须在 `待您处理.md` 里有用户能找到的对应条目（2026-12-16 用户要求）。

    用户原话：
    > 「另外你说的三个缺口，可以先添加入待我处理，以后都是这个规则」
    > 「加这道门禁吧。」

    **这道门禁防的是什么**：我查出问题 → 只登记进 TASKS.md → 用户永远不知道
    有这件事。TASKS 是给接手方看的，待您处理是给用户看的，**两份都得有**，
    但以前没有任何机制保证第二份不会漏。T-918/T-919/T-920 就是这样挂了很久：
    TASKS 里写得清清楚楚，用户那边一个字都没有。

    ## 为什么用「编号对编号」而不是「标题词对标题词」

    第一版试过拿标题里的引号词/反引号标识符做锚点，**立刻误报 5 条**：
    T-918 的锚点是 `FeishuSetupCard.qml`、T-919 是 `ChatPanel.qml`——
    而 `check_todo_lean` 明令清单**不许写技术细节**，这些文件名不可能出现在
    清单里。两个约束互相打架，锚点方案必然误报。

    正确做法是让两边各说各自的语言：
      - **TASKS.md 里**（技术侧）写指针：`待确认·告知#5` / `待确认·无需告知`
      - **待您处理.md 里**（用户侧）保持纯人话，只有编号 `| 5 |`

    门禁只校验指针与编号是否对得上——这是能 100% 机械判定的（D-46）。

    ## 判据

    ① 状态含「待确认」的行，状态列**必须**带 `告知#N` 或 `无需告知`。
       不写就报错——强制作者当场做一次"这件事用户要不要知道"的判断，
       而不是含糊地挂个"待确认"就当交代过了。
    ② 写了 `告知#N`，清单「需要您决定」表里**必须**存在第 N 行。
       防止指针指向一个已经删掉的条目（用户上次处理完我就删条目，
       指针会悬空——这正是 T-926 里依赖列悬空引用的同类问题）。

    ## 反向验证（写完立刻做）

    ① 把某行的 `告知#N` 改成裸 `待确认` → 必须报红；
    ② 把 `告知#7` 改成 `告知#99`（清单没有第 99 项）→ 必须报红。
    """
    print("[12] 待确认任务是否都在「待您处理」里有对应条目")
    tasks_path = os.path.join(root, "docs", "dev", "TASKS.md")
    todo_path = os.path.join(root, "docs", "todo", "待您处理.md")
    for p, label in ((tasks_path, "TASKS.md"), (todo_path, "待您处理.md")):
        if not os.path.isfile(p):
            fail(errors, f"{label} 不存在，无法校验待确认任务是否已告知用户")
            return

    # 清单「需要您决定」表里的编号集合。只认 `| N |` 开头的行。
    todo_ids = set()
    in_decide = False
    for line in read(todo_path).split("\n"):
        st = line.strip()
        if st.startswith("## "):
            in_decide = "需要您决定" in st
            continue
        if in_decide:
            m = re.match(r"^\|\s*(\d+)\s*\|", st)
            if m:
                todo_ids.add(int(m.group(1)))

    pending = declared = 0
    for line in read(tasks_path).split("\n"):
        if not line.startswith("| T-"):
            continue
        parts = split_md_row(line)
        if len(parts) < 9:
            continue
        tid, status = parts[0], parts[5]
        if "待确认" not in status:
            continue
        pending += 1

        m = re.search(r"告知\s*#\s*(\d+)", status)
        if m:
            n = int(m.group(1))
            if n not in todo_ids:
                fail(errors, f"TASKS.md {tid} 标明「告知#{n}」，但「待您处理.md」的"
                             f"需要您决定表里没有第 {n} 项（指针悬空：用户去翻会找不到）。"
                             f"当前清单有：{sorted(todo_ids)}")
            else:
                declared += 1
            continue
        if "无需告知" in status:
            declared += 1
            continue

        fail(errors, f"TASKS.md {tid} 状态是「待确认」，但没有说明用户要不要知道。"
                     f"状态列必须写成「待确认·告知#N」或「待确认·无需告知」——"
                     f"不写就等于既没告知用户、也没人知道该不该告知")

    if pending == 0:
        print("  ✅ 无「待确认」任务，无需告知项")
    else:
        print(f"  ✅ {declared}/{pending} 条待确认任务已声明告知去向"
              f"（清单现有 {len(todo_ids)} 个决策项）")


def check_entry_doc(root, errors):
    """[10] 入口文档的位置与"单文档可接手"程度（2026-12-14 用户要求）。

    用户原话："**只需要发送这个文件**，ai 按这个文件内容去读取，就可以了解我们整个
    项目逻辑……**把 ai 读取的入口文档从 docs 内去掉，放在 `F:\\桌面宠物` 目录下**"，
    并明确入口是 **`AI_WORK_GUIDE.md`**（不是 AI-接手总纲——我曾认错，用户当场纠正）。

    四条判据，全部直接来自这句话：
      ① 必须存在 **仓库根目录** 的 `AI_WORK_GUIDE.md`；
      ② `docs/dev/` 下**不能**再有同名文件——两份并存时改了一份另一份就是错的，
         比只有一份更糟（用户明确说"从 docs 内去掉"）；
      ③ README 必须用**可点的相对链接**指向它（人工读者顺着 README 找得到；
         只出现文件名不算，点不动等于没有）；
      ④ 它必须**自包含到能开工**：含项目定位、六层架构、铁律、阅读顺序表、
         验证命令。缺了任何一项，"只发这一个文件"就不成立，接手者还得让用户补。

    为什么值得做成门禁（D-52 判据"能不能机械判定"）：位置、唯一性、链接可达、
    关键词是否出现——四条全是机械可判的。而它一旦腐化，代价是**交给别人的 AI
    直接走错路**，用户不会每次都检查。
    """
    print("[10] 入口文档位置与单文档可接手性")
    entry = "AI_WORK_GUIDE.md"
    entry_path = os.path.join(root, entry)

    if not os.path.isfile(entry_path):
        fail(errors, f"根目录缺入口文档 {entry}（用户要求：AI 接手的入口文档放仓库根目录）")
        return
    body = read(entry_path)

    stale = os.path.join(root, "docs", "dev", entry)
    if os.path.isfile(stale):
        fail(errors, f"docs/dev/{entry} 仍然存在——入口文档只能有一份（在根目录）。"
                     f"两份并存时改了一份、另一份就是错的")
    else:
        print(f"  ✅ 只有一份，在仓库根目录")

    readme = os.path.join(root, "README.md")
    if os.path.isfile(readme):
        if f"]({entry})" in read(readme) or f"](./{entry})" in read(readme):
            print(f"  ✅ README → {entry}（相对链接可达）")
        else:
            fail(errors, f"README.md 没有指向根目录 {entry} 的相对链接（只写文件名不算）")

    # 单文档可接手：这几样缺一样，接手者就得回来问用户
    #
    # 2026-12-14 补「用户边界」：审查时发现阅读顺序表第 0 行承诺本文含"用户边界"，
    # 而正文里**根本没有这一节**——用户边界散在 DIRECTIVES 各处，接手者只会踩上去。
    # 这类"表里承诺了、正文没有"的不一致，正是 §〇 那张表最容易腐化的地方：
    # 表是给人做导航的，导航指向一个不存在的地方，比没有导航更坏。
    # 判据仍是机械可判的（标题在不在），所以照 D-52 收进门禁。
    needed = [
        ("产品定位", ("办公助手",)),
        ("六层架构", ("六层", "单向依赖")),
        ("项目铁律", ("铁律",)),
        ("用户边界", ("用户边界",)),
        ("阅读顺序表", ("接手阅读顺序",)),
        ("第一件事", ("接手后第一件事",)),
        ("验证命令", ("selftest", "preflight")),
        # 提交路径上的两条硬门禁：不知道它们，第一次提交就会被拒
        ("分支约束", ("-Action New", "direct-main")),
        ("自测证据", ("selftest-passed",)),
    ]
    missing = [name for name, keys in needed
               if not all(k in body for k in keys)]
    # 「用户边界」单独判**标题存在**，不能靠关键词计数。
    # 负向验证实测：把标题改成 `## 一之二、X用户X` 之后，正文别处仍有
    # "用户边界" 三个字（阅读顺序表第 0 行就写着），计数判据照旧通过——
    # 而那一节实际上已经没了。**"出现过这个词"和"这一节还在"是两件事**
    # （与 T-263 的"总数对 ≠ 每条都在"同源）。
    if not re.search(r"^##+\s*一之二、用户边界", body, re.M):
        missing.append("用户边界（小节标题缺失）")
    if missing:
        fail(errors, f"{entry} 缺少「只发这一个文件就能接手」所需的内容："
                     f"{'、'.join(missing)}")
    else:
        print(f"  ✅ {entry} 自包含：产品定位 / 六层架构 / 铁律 / 用户边界 / 阅读顺序 / "
              f"第一件事 / 验证命令 / 分支约束 / 自测证据")


def check_requirement_fields(root, errors):
    """[9] 需求单必须具备八类信息（WORKFLOW 阶段 1 门禁，2026-12-14 补）。

    为什么补这一项：
      `WORKFLOW` 阶段 1 的门禁原文是「需求单 8 个字段齐全」，但**从来没有脚本查它**。
      实测 16 份需求单里，按模板的章节号（`## 1.` ~ `## 8.`）判有 2 份"缺字段"，
      而按语义判则是齐全的——两份用的是中文序号（`## 一、原始诉求`）+「非目标」
      而非「范围外」。**这说明不能用章节号判**：模板说"8 个字段"，意思是
      "8 类信息"，不是"8 个特定标题"。

    判据（按语义，不按标题）：
      每条需求单必须能定位到这五类**实质内容**——
        ① 背景/问题（为什么做）  ② 目标（做成后用户能做什么）
        ③ 验收标准（怎么算做完）  ④ 范围外/非目标（明确不做什么）
        ⑤ 风险/遗留（有什么坑）
      模板里的"用户故事""依赖""优先级与理由"不作硬性要求：它们是**辅助表达**，
      缺了不影响"这个需求说清了没有"，强求只会让人为了过检去凑标题。

    这是**放宽之后的判据**，与 WORKFLOW 的"8 个字段"不矛盾——那段话的意图
    （需求要说清背景/目标/验收/边界/风险）被完整保留，只是不再绑定标题格式。
    """
    print("[9] 需求单信息完整性（WORKFLOW 阶段 1 门禁）")
    req_dir = os.path.join(root, "docs", "dev", "requirements")
    if not os.path.isdir(req_dir):
        print("  ⚠ 无 requirements/ 目录，跳过")
        return

    SEMANTIC = {
        "背景/问题": ("背景", "问题定位", "原始诉求", "缘起", "为什么"),
        "目标": ("目标", "要实现", "做成后", "诉求"),
        "验收标准": ("验收标准", "验收", "判定"),
        "范围外/非目标": ("范围外", "非目标", "不做", "不包含"),
        "风险/遗留": ("风险", "遗留", "注意"),
    }

    checked = 0
    for fn in sorted(os.listdir(req_dir)):
        if not fn.startswith("REQ-") or not fn.endswith(".md") or "TEMPLATE" in fn:
            continue
        checked += 1
        text = read(os.path.join(req_dir, fn))
        missing = [name for name, alts in SEMANTIC.items()
                   if not any(a in text for a in alts)]
        if missing:
            fail(errors, f"需求单 {fn} 缺少实质内容：{'、'.join(missing)}"
                         f"——WORKFLOW 阶段 1 要求需求说清背景/目标/验收/边界/风险")

    if checked == 0:
        print("  ⚠ requirements/ 下没有需求单，跳过")
    else:
        print(f"  ✅ {checked} 份需求单均含背景/目标/验收/边界/风险五类信息")


def check_image_refs(root, errors):
    """[11] 文档里的图片引用必须真的存在（T-292 新增）。

    为什么要有这一项（真实缺口）：
      上一轮已经"全量核对过文字"，README 里却还挂着一张 260×300 的**超人猫**图
      ——那是宠物形态的产物，而宠物在 T-288 已整体删除。文字查完了、图片没查，
      所以用户一眼就看出来了。

      同类问题不止一处：`docs/design/screenshots/` 里还躺着 13 张
      「灵宠设置」「右键菜单浮在宠物旁」的图，被 UI-DESIGN-SPEC 的验收标准
      当证据引用着。**这些引用全都能"解析成功"**（文件确实在），
      所以原来的链接校验一条都不会报——问题不是死链，是**活链指向过时内容**。

      后者没法机械判定（得看图、得知道产品现状），但前者的反面可以做：
      **文件不存在时必须报错**。

      覆盖范围说清楚（不夸大）：`[3b]` 已经用 `LINK_RE` 查了 7 份核心文档的
      相对链接，README 的图片本身也在其中——所以这一项**对 README 是重复的**，
      负向测试里同一处会报 3 条（[3] [3b] 各一条，我这里一条）。
      真正新增的是**其余全部 md**：`docs/dev/TASKS.md`、`DIRECTIVES.md`、
      `DELIVERY.md` 这些台账不在 `[3b]` 的 CORE 列表里，图片删了、改名了，
      原来的门禁一条都不会响。本次归档 13 张截图，正是靠这一项才能守住
      台账里那些 `docs/design/screenshots/xxx.png` 的路径。

    判据：全仓 md 里每个 `![alt](src)` 的 src（跳过 http/#/data），
    按该 md 所在目录解析，必须存在。html 暂不查（本项目 html 由脚本生成，无 img）。
    """
    print("[11] 文档图片引用存在性")
    IMG_RE = re.compile(r"!\[[^\]]*\]\(([^)\s]+)")
    checked = broken = 0
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = [d for d in dirnames if d not in IGNORED_DIRS]
        for fn in sorted(filenames):
            if not fn.endswith(".md"):
                continue
            path = os.path.join(dirpath, fn)
            rel_doc = os.path.relpath(path, root).replace(os.sep, "/")
            text = read(path)
            for src in IMG_RE.findall(text):
                if src.startswith(("http://", "https://", "data:", "#")):
                    continue
                src = src.split("#", 1)[0]
                if not src:
                    continue
                checked += 1
                full = os.path.normpath(os.path.join(dirpath, src))
                if not os.path.exists(full):
                    broken += 1
                    fail(errors, f"{rel_doc}：图片不存在 → {src}"
                                 f"（文档挂着一张打不开的图，读者只会以为产品坏了）")
    if broken == 0:
        print(f"  ✅ {checked} 处图片引用全部可达")


def main():
    bad = _cliargs.reject_unknown(sys.argv, script_name="check-doc-sync.py")
    if bad:
        return bad
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    root = os.path.normpath(root)
    print(f"关联文档同步检查  项目根：{root}\n")
    errors = []
    check_assertion_numbers(root, errors)
    check_dir_tree(root, errors)
    check_doc_map_links(root, errors)
    check_hook_enabled(root, errors)
    check_task_traceability(root, errors)
    check_doc_facts(root, errors)
    check_doc_orphans(root, errors)
    check_todo_lean(root, errors)
    check_requirement_fields(root, errors)
    check_entry_doc(root, errors)
    check_image_refs(root, errors)
    check_pending_has_user_item(root, errors)
    print()
    if errors:
        print(f"❌ 发现 {len(errors)} 处文档失同步：")
        for e in errors:
            print(f"   - {e}")
        return 1
    print("✅ 关联文档同步检查通过：断言编号、目录树、文档地图链接、门禁状态、任务可追溯性、"
          "文档事实、孤儿文档、待办精简、需求单完整性、图片引用、待确认告知均一致")
    return 0


if __name__ == "__main__":
    sys.exit(main())
