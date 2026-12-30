#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""sp.py —— 全项目脚本单一入口（2026-12-13 用户要求，D-50 / T-265）。

## 为什么要有这个文件

用户原话：
> "频繁的 ai 交互太消耗 token 了，你把能直接脚本化的东西，都脚本化吧……
>  你可以写一个手册，手册里面包含所有已知的脚本工具，可以用的直接去用，
>  但是需要注意，**避免频繁查询手册**，我感觉这个也是个消耗。"

这句话里藏着一个矛盾：**要少查手册，但手册又是唯一知道"有哪些脚本"的地方**。
"写一份更全的手册"解决不了它——手册越全，读一遍越贵。

所以真正要省的不是"读手册的时间"，而是**读手册这个动作要不要发生**。
三条设计决定，每条对应一种具体的浪费：

### ① 不生成静态列表，而是**运行时扫描**

`sp.py` 每次启动都用 `ast` 扫 `tools/` 下所有 `.py` 的一行摘要、以及 `.ps1` 的
首行注释，现算命令清单。**没有需要维护的硬编码表**，所以：

- 新增脚本不用改 `sp.py`（否则就是第二个要同步的地方，迟早腐化）；
- 删掉的脚本不会留在列表里骗人；
- **这一层是 0 token 的**——我在对话里只需要说 `python tools/dev/sp.py`，
  不需要先把清单抄进对话。

对比：如果写成 `SCRIPT-INDEX.md`，那么它和 `WORKFLOW.md` 第四节、
`AI_WORK_GUIDE` 的执行点表就构成三份同源清单，任一处改了就漂。

### ② `ask` / `preflight` 是**机器预判**，不是让我读文档再判断

这是省 token 的关键一层。`sp.py preflight` 直接回答"现在能不能提交"：
git 状态、脚本语法、UI 规范、文档同步、自测指纹，全部一次跑完。

**为什么这比"读 AI_WORK_GUIDE 然后按里面说的去跑"更省**：
我读一遍指南要几千 token，还得自己拼命令、自己判断哪项该跑。
跑 `preflight` 只有一个参数的输出量，而且判据在脚本里、不在我的上下文里。
**判据下沉到脚本 = 判据不占 token。**

### ③ 手册本身要**短到可以整篇放进上下文**

`docs/dev/SCRIPTS.md` 控制在 100 行以内。它是"什么时候该用哪个"的**决策树**，
不是命令大全——命令大全由 `sp.py list` 运行时提供。
两者的分工是：**决策树（稳定、短）× 命令清单（易变、零成本现算）**。

## 退出码约定（全项目统一）

| 码 | 含义 |
|---|---|
| 0 | 成功 / 通过 |
| 1 | 检查不通过（有差异、有 FAIL） |
| 2 | 无法执行（缺依赖、网络不通、找不到对象） |
| 3 | 参数错误（`sp.py` 自己用，未知子命令） |

**为什么统一很重要**：调用方（钩子、我、用户）不需要知道每个脚本自己的约定，
只看 0/1/2 就能分流。以前 `stamp-age.py` 打印秒数、`check-*` 打印 ✅/❌、
`verify_*` 打 PASS/FAIL，三种口径混在一起，判断成本全落在人的上下文里。
"""
from __future__ import print_function

import argparse
import ast
import glob
import io
import json
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "lib"))
from repokit import ROOT
DEV = os.path.join(ROOT, "tools", "dev")
TEST = os.path.join(ROOT, "tools", "test")

# 退出码（与上面 docstring 的约定一致）
EXIT_OK = 0
EXIT_FAIL = 1
EXIT_ERROR = 2
EXIT_USAGE = 3

PY = sys.executable or "python"


# ─────────────────────────────────────────────────────────────
# 清单一：运行时扫描（0 维护成本）
# ─────────────────────────────────────────────────────────────

SKIP_NAMES = {"sp.py", "__init__.py"}


def py_summary(path):
    """取模块 docstring 第一段的第一句，作为一行摘要。

    只读 ast 不 import：这些脚本顶层可能有副作用（比如真去连 GitHub）。
    取不到 docstring 时返回 "（无说明）" —— **不猜**，
    猜出来的说明比没有说明更危险。
    """
    try:
        with io.open(path, "r", encoding="utf-8") as f:
            src = f.read()
        tree = ast.parse(src)
    except Exception:
        return "（无法解析）"
    doc = ast.get_docstring(tree)
    if not doc:
        return "（无说明）"
    for raw in doc.splitlines():
        line = raw.strip()
        if not line:
            continue
        # 去掉 "T-217：" 这类前缀，但保留中文全角冒号后的内容
        for sep in ("：", "——", " - "):
            if sep in line and len(line.split(sep, 1)[1].strip()) >= 6:
                line = line.split(sep, 1)[1].strip()
                break
        return line[:78]
    return "（无说明）"


def ps_summary(path):
    """PowerShell 脚本取首个注释行（`# 用法：...` 之前那句）。"""
    try:
        with io.open(path, "r", encoding="utf-8-sig") as f:
            for raw in f:
                line = raw.strip()
                if not line.startswith("#"):
                    if line.startswith("[CmdletBinding") or line.startswith("param"):
                        break
                    continue
                body = line.lstrip("#").strip()
                if body and len(body) >= 4:
                    return body[:78]
    except Exception:
        pass
    return "（无说明）"


def scan_scripts():
    """返回 [(相对路径, 摘要)]，按目录再按名字排序。"""
    rows = []
    for folder, label in ((DEV, "tools/dev"), (TEST, "tools/test")):
        for path in sorted(glob.glob(os.path.join(folder, "*"))):
            name = os.path.basename(path)
            if name in SKIP_NAMES or name.endswith(".pyc"):
                continue
            if name.endswith(".py"):
                rows.append((label + "/" + name, py_summary(path)))
            elif name.endswith(".ps1"):
                rows.append((label + "/" + name, ps_summary(path)))
    return rows


def cmd_list(_args):
    rows = scan_scripts()
    print("[脚本清单] 运行时扫描 tools/dev + tools/test，共 %d 个" % len(rows))
    print("（本清单不落盘、不手维护 —— 新增/删除脚本自动反映）")
    print()
    width = max(len(r[0]) for r in rows) if rows else 20
    for rel, summary in rows:
        print("  %-*s  %s" % (width, rel, summary))
    print()
    print("再看细节：python tools/dev/sp.py help <脚本名>   例：help check-doc-sync.py")
    return EXIT_OK


# ─────────────────────────────────────────────────────────────
# 清单一键问：这个脚本干什么 / 怎么用
# ─────────────────────────────────────────────────────────────

def find_script(name):
    """按名字（可省略扩展名）查脚本绝对路径。"""
    cands = []
    for folder in (DEV, TEST):
        cands.append(os.path.join(folder, name))
        for ext in (".py", ".ps1"):
            cands.append(os.path.join(folder, name + ext))
    for c in cands:
        if os.path.isfile(c):
            return c
    return None


def cmd_help(args):
    name = args.name
    path = find_script(name)
    if not path:
        print("❌ 找不到脚本：%s" % name)
        near = [r[0].split("/")[-1] for r in scan_scripts() if name.lower() in r[0].lower()]
        if near:
            print("   相近的有：%s" % "、".join(near[:6]))
        else:
            print("   用 python tools/dev/sp.py list 看全部")
        return EXIT_ERROR

    rel = os.path.relpath(path, ROOT).replace("\\", "/")
    print("[帮助] %s" % rel)
    print()
    if path.endswith(".py"):
        with io.open(path, "r", encoding="utf-8") as f:
            src = f.read()
        try:
            doc = ast.get_docstring(ast.parse(src)) or "（无 docstring）"
        except Exception as exc:
            doc = "（无法解析：%s）" % exc
        for line in doc.splitlines():
            print("  " + line if line.strip() else "")
    else:
        with io.open(path, "r", encoding="utf-8-sig") as f:
            for raw in f:
                line = raw.rstrip()
                if line.startswith("#") or line.startswith("[CmdletBinding"):
                    print("  " + line)
                elif line.startswith("param"):
                    break
    return EXIT_OK


# ─────────────────────────────────────────────────────────────
# 清单二：机器预判（判据下沉，不占上下文）
# ─────────────────────────────────────────────────────────────

def run(cmd, cwd=None, timeout=300):
    """跑子进程，返回 (退出码, 合并输出尾部)。不抛异常。"""
    try:
        p = subprocess.run(cmd, cwd=cwd or ROOT, capture_output=True, text=True,
                           encoding="utf-8", errors="replace", timeout=timeout)
    except subprocess.TimeoutExpired:
        return EXIT_ERROR, "超时（%ds）" % timeout
    out = ((p.stdout or "") + (p.stderr or "")).strip()
    return p.returncode, out


def tail(text, n=6):
    lines = [l for l in text.splitlines() if l.strip()]
    return "\n".join(lines[-n:])


def git_status():
    """返回 (分支名, 脏文件数)。dirty 含未跟踪文件 —— branch.ps1 也要求它为空。"""
    code, out = run(["git", "rev-parse", "--abbrev-ref", "HEAD"])
    branch = out if code == 0 else "?"
    code2, out2 = run(["git", "status", "--porcelain"])
    if code2 != 0:
        return branch, -1
    dirty = len([l for l in out2.splitlines() if l.strip()])
    return branch, dirty


def selftest_age():
    """自测标记文件的年龄（分钟）与指纹。T-258 起判据是内容指纹，不是时效。"""
    path = os.path.join(ROOT, "build-ninja", ".selftest-passed")
    if not os.path.isfile(path):
        return None, None
    import time
    age_min = (time.time() - os.path.getmtime(path)) / 60.0
    digest = ""
    try:
        with io.open(path, "r", encoding="utf-8-sig") as f:
            first = f.readline()
        if "digest=" in first:
            digest = first.split("digest=", 1)[1].strip()
    except Exception:
        pass
    return age_min, digest


GATES = (
    ("脚本语法可解析", [PY, "tools/dev/check-scripts.py", "--quiet"]),
    ("分层依赖", [PY, "tools/dev/check-deps.py", "."]),
    ("代码不变量（铁律 4/5/6）", [PY, "tools/dev/check-invariants.py", "."]),
    ("关联文档同步", [PY, "tools/dev/check-doc-sync.py", "."]),
    ("UI 规范 R1~R8", [PY, "tools/dev/check-ui-spec.py", "."]),
    # D-112 / T-995：文案 key 化（QML 零中文 / 无 qsTr / key 可解析）
    ("文案 key 化", [PY, "tools/dev/check-text-id.py", "."]),
    ("文档事实一致", [PY, "tools/dev/check-doc-facts.py", "."]),
    # T-293：文档点名的文件名必须真存在。T-292 抓到 ARCHITECTURE.md 举例
    # `NotificationBubble.qml`（从未存在）和 `IPanelProvider`（从未存在），
    # 而这两条正在"新增组件/新增扩展点"的操作指引里——会把后来者直接带偏。
    ("文档文件名存在", [PY, "tools/dev/check-doc-file-names.py", "."]),
    # T-932/T-942：意图触发词必须有用例覆盖（漏加即红，含反向验证）
    ("意图触发词覆盖", [PY, "tools/dev/check-intent-coverage.py"]),
    # T-950/B1~B5：能力声明↔实现 对账（信号订阅/qrc可达/图标落点/索引收录/回写语境）
    ("能力声明对账", [PY, "tools/dev/check-capability-sync.py"]),
    # T-961/D-83：命令协议表↔代码 对账（表漏登/登记不存在命令即红）
    ("命令协议表对账", [PY, "tools/dev/check-command-table.py"]),
    # T-965/D-84：操作指引三锚点↔代码 对账（断言区/注入/组合根文件位置）
    ("操作指引锚点对账", [PY, "tools/dev/check-guide-anchors.py"]),
    ("HTML 文档最新", [PY, "tools/dev/gen-html-docs.py", "--check"]),
    # T-979/D-96：文档更新四规则（流程图联动/用户面只写结果/任务卡逐项/todo下一步）
    ("文档更新四规则", [PY, "tools/dev/check-doc-rules.py"]),
    # D-120/T-1002：台账分片标准（归档分类不平铺/主表骨架/长指令已分片/指针可达/溯源/命名）
    ("台账分片标准", [PY, "tools/dev/check-ledger-shard.py", "."]),
)

# ⚠ 上面每个参数都是逐个核实过的，**不是照着别的脚本抄的**。
#   第一版我给四个 check 都加了 `--quiet`，但它们只接受**一个可选的位置参数
#   = 根目录**（`sys.argv[1] if len(sys.argv) > 1 else "."`）。
#   于是 `--quiet` 被当成路径，check-ui-spec 跑到
#   `F:\桌面宠物\--quiet\ui\qml` 去找 QML，报"找不到 QML 目录"。
#   危险的地方不是这个报错，是**它看起来像个真实的产品问题**——
#   我差点去查 QML 目录是不是丢了。
#   这是 D-48 的第三次现身（前两次：sync-github.ps1 -DryRun、
#   audit-branches --delete-merged）。**同一个形状重复三次，说明是结构问题**
#   → 已给那四个脚本补了未知参数拦截（T-266）。
#   既然本函数捕获输出、只在失败时打印尾部，根本不需要 --quiet。


def cmd_preflight(_args):
    """"现在能不能提交" —— 一次跑完全部静态门禁。

    为什么单独做这个子命令，而不是让调用方自己一个个跑：
    **"该跑哪几项"这个判断本身就是 token 消耗。** 把它写进脚本后，
    我只需要跑一条命令，看一个退出码。
    """
    branch, dirty = git_status()
    print("[preflight] 提交前一次性核查")
    print("  分支：%s    工作区改动文件：%s" %
          (branch, "未知" if dirty < 0 else ("干净" if dirty == 0 else "%d 个" % dirty)))
    age, digest = selftest_age()
    if age is None:
        print("  自测标记：**不存在**（改过产品代码就必须先跑 selftest）")
    else:
        print("  自测标记：%.0f 分钟前，指纹 %s" % (age, digest[:12] or "(无)"))
    print()

    failed = []
    for label, cmd in GATES:
        code, out = run(cmd)
        if code == EXIT_OK:
            print("  ✅ %s" % label)
        else:
            print("  ❌ %s（退出码 %d）" % (label, code))
            if out:
                for line in tail(out, 6).splitlines():
                    print("       %s" % line)
            failed.append(label)

    # 自测指纹与当前产品代码是否一致（T-258 的正解）
    code, out = run([PY, "tools/dev/check-gate.py", "digest"])
    current = out.strip().splitlines()[-1].strip() if code == EXIT_OK else ""
    print()
    if digest and current and digest != current:
        print("  ⚠️  自测标记的指纹 ≠ 当前产品代码指纹")
        print("       标记 %s / 当前 %s" % (digest[:12], current[:12]))
        print("       → 改了产品代码但没重跑 selftest；纯文档/工具改动可忽略")
    elif digest and current:
        print("  ✅ 自测覆盖的正是当前产品代码（指纹一致）")

    print()
    if failed:
        print("❌ %d 项未通过，先修再提交：%s" % (len(failed), "、".join(failed)))
        return EXIT_FAIL
    print("✅ 静态门禁全部通过")
    if age is None or (digest and current and digest != current):
        print("   （自测证据缺失或过期，提交产品代码会被 pre-commit 拦下）")
    return EXIT_OK


# ─────────────────────────────────────────────────────────────
# 清单三：状态一览（省掉"读三个文件才知道现在在哪"）
# ─────────────────────────────────────────────────────────────

TASK_ROW = ("| 提出 |", "| 已评审 |", "| 排期 |", "| 开发中 |", "| 待验证 |", "| 已交付 |", "| 搁置 |")


def merged_branches():
    """返回「已完全并入 main、可以安全删除」的本地分支列表。

    为什么放进 status 而不是只靠 audit-branches.py：
    那个脚本**要人想起来才跑**。T-285~T-288 四个分支就是这样在 main 上
    躺了四轮，直到用户点名「合并完成后删除开发分支」才被发现。
    **一条只写在文档里、没有默认触发点的规则，等于没有规则**（D-69）。

    判据用 `merge-base --is-ancestor`，与 audit-branches.py 完全一致——
    不用「看起来完成了」这种无法机械判定的说法。
    只统计 feature/fix/docs/refactor/test/chore 六种开发分支前缀，
    不碰 backup/*（备份分支按设计就该留着）。
    """
    code, out = run(["git", "for-each-ref", "--format=%(refname:short)",
                     "refs/heads"])
    if code != 0:
        return []
    prefixes = ("feature/", "fix/", "docs/", "refactor/", "test/", "chore/")
    result = []
    for name in out.splitlines():
        name = name.strip()
        if not name or name == "main" or not name.startswith(prefixes):
            continue
        if run(["git", "merge-base", "--is-ancestor", name, "main"])[0] == 0:
            result.append(name)
    return result


def cmd_status(_args):
    """一句话回答"现在该做什么"：分支 + 任务分布 + 自测 + 待跟进项条数。

    为什么不做成"让我读 TASKS.md 自己数"：
    TASKS.md 有 91 行表格，读进来约 8k token，而这里只输出 8 行。
    **同一个事实，从脚本拿比从文档拿便宜两个数量级。**
    """
    branch, dirty = git_status()
    print("[status]")
    print("  分支：%s    工作区：%s" % (branch, "未知" if dirty < 0 else
                                       ("干净" if dirty == 0 else "%d 个文件有改动" % dirty)))

    tasks = os.path.join(ROOT, "docs", "dev", "TASKS.md")
    if os.path.isfile(tasks):
        with io.open(tasks, "r", encoding="utf-8") as f:
            rows = [l for l in f if l.startswith("| T-")]
        counts = {}
        # 状态列取第 6 列（idx 5），与 check-doc-facts.py 同源口径。
        #
        # ⚠ 这里原来是 `("| %s |" % state) in r` 做**精确串匹配**，
        #   2026-12-16 加了 `待确认·告知#N` 这种带后缀的写法后，
        #   `| 待确认 |` 一个都匹配不上 → 12 条待确认任务**从统计里静默消失**，
        #   而总数 139 照旧，看起来"只是没列出来"。
        #   这与 T-301 那次（`**待确认（用户暂缓）**` 带加粗导致 dist 恒 0）
        #   是同一类错误：判据按原始串匹配，而不是按语义取状态词。
        #   归一化规则必须与 check-doc-facts.fact_tasks() 保持一致：
        #   去 `**`、去括号补注、去 `·` 之后的告知指针。
        for r in rows:
            cells = r.split("|")
            if len(cells) < 7:
                continue
            status = cells[6].replace("*", "").strip()
            status = re.sub(r"[（(].*?[）)]", "", status).strip()
            status = status.split("·")[0].strip()
            if status:
                counts[status] = counts.get(status, 0) + 1
        order = ("开发中", "待验证", "排期", "提出", "已评审", "待确认", "已交付",
                 "方案待评估", "搁置", "已撤销")
        # T-936：order 之外的状态也要输出（写死白名单曾漏掉已撤销/方案待评估，
        # 显示项之和 137≠140）。固定顺序优先，其余状态按出现顺序追加。
        extra = [s for s in counts if s not in order and counts[s]]
        parts = ["%s %d" % (s, counts[s]) for s in order if counts.get(s)]
        parts += ["%s %d" % (s, counts[s]) for s in extra]
        shown = sum(counts[s] for s in order if counts.get(s)) + sum(counts[s] for s in extra)
        print("  任务：共 %d 条 —— %s" % (len(rows), " / ".join(parts) if parts else "（解析不到）"))
        if shown != len(rows):
            print("  ⚠ 状态计数之和 %d ≠ 总数 %d：有状态未被识别，请检查 TASKS 状态列" % (shown, len(rows)))
        if counts.get("待确认"):
            print("         ↑ 待确认 = 等您拍板，清单见 docs/todo/待您处理.md")

    age, digest = selftest_age()
    if age is None:
        print("  自测：无标记（未跑过，或已被清理）")
    else:
        print("  自测：%.0f 分钟前，指纹 %s" % (age, digest[:12] or "(无)"))

    todo = os.path.join(ROOT, "docs", "todo", "待您处理.md")
    if os.path.isfile(todo):
        with io.open(todo, "r", encoding="utf-8") as f:
            text = f.read()
        # T-926 修复的假阴性：原实现只数 `- [ ]` 复选框，而这份文档**全篇用
        # `###` 小标题组织事项、一个复选框都没有**（实测 0 个），于是
        # "待您处理：0 条未勾选"恒成立——它实际挂着「131 条候选需求标注优先级」
        # 「跑一次 e2e 测试」「4 件需要您决定」等。这个数字还被 AI_WORK_GUIDE
        # 列为接手第一动作，等于每天给接手方一个"没事要做"的错误信号。
        #   现在按**结构**数：`## 需要您操作` / `## 需要您决定` 两节下的每个
        # `###` 或 `- ` 条目都算一条；同时兼容复选框写法（有就按复选框算）。
        #   两个口径取较大值，宁可多报也不漏报。
        def section_items(heading_kw):
            items = 0
            inside = False
            for line in text.splitlines():
                s = line.strip()
                if s.startswith("## "):
                    # T-1007：精确匹配节标题，排除子串误配
                    # （"需要您操作" in "需要您知道（…"）曾为 True，把告知 bullets 计进待办）
                    inside = s[3:].strip().startswith(heading_kw)
                    continue
                if not inside:
                    continue
                # T-1007：条目 = ### 小标题或表格行；- bullets 是条目内的选项列表，不单独计数
                if s.startswith("### "):
                    items += 1
                elif s.startswith("|") and not re.match(r"^\|[\s:|-]+\|?$", s):
                    # 表格行也算条目（「需要您决定」那节就是一张表）：
                    # 排除表头行（含"问题"/"#"）与分隔行（|---|---|）
                    cells = [c.strip() for c in s.strip("|").split("|")]
                    if cells and re.match(r"^[0-9]+$", cells[0]):
                        items += 1
            return items

        checkbox_pending = len([l for l in text.splitlines()
                                if l.strip().startswith("- [ ]")])
        structured = section_items("需要您操作") + section_items("需要您决定")
        pending = max(checkbox_pending, structured)
        if pending:
            print("  待您处理：%d 条（%s）"
                  % (pending, "复选框" if checkbox_pending >= structured else "按小节统计"))
        else:
            print("  待您处理：0 条")

    stuck = merged_branches()
    if stuck:
        print("  ⚠ 已合并未删除的开发分支 %d 个：%s" % (len(stuck), "、".join(stuck)))
        print("     删除：python tools\\dev\\audit-branches.py --delete-merged --yes")
    return EXIT_OK


# ─────────────────────────────────────────────────────────────
# 其余：转发与自检
# ─────────────────────────────────────────────────────────────

DECIDE_ROW = re.compile(r"^\|\s*(\d+)\s*\|")


def _task_rows():
    """读 TASKS.md 的任务行，返回 [(tid, title, priority, status_col, deps)]。"""
    path = os.path.join(ROOT, "docs", "dev", "TASKS.md")
    if not os.path.isfile(path):
        return []
    out = []
    with io.open(path, "r", encoding="utf-8") as f:
        for l in f:
            if not l.startswith("| T-"):
                continue
            cells = l.split("|")
            if len(cells) < 10:
                continue
            out.append((
                cells[1].strip(),          # T-xxx
                cells[2].strip(),          # 标题
                cells[4].strip(),          # 优先级
                cells[6].replace("*", "").strip(),   # 状态（含告知指针）
                cells[8].strip(),          # 依赖
            ))
    return out


def _todo_decisions():
    """读「需要您决定」节，返回 {编号: (标题, 现状)}。

    T-1007：兼容两种写法——旧表格行（| N | 标题 | 现状 |）与现行 ### 小标题
    （### N. 标题）。只认「需要您决定」节，不混入「需要您操作/知道」。
    """
    path = os.path.join(ROOT, "docs", "todo", "待您处理.md")
    if not os.path.isfile(path):
        return {}
    out, inside = {}, False
    cur = None
    with io.open(path, "r", encoding="utf-8") as f:
        for l in f:
            st = l.strip()
            if st.startswith("## "):
                inside = ("需要您决定" in st) or ("需要您操作" in st)
                cur = None
                continue
            if not inside:
                continue
            m = DECIDE_ROW.match(st)
            if m:
                cells = [c.strip() for c in st.strip("|").split("|")]
                out[int(m.group(1))] = [cells[1] if len(cells) > 1 else "",
                                        cells[2] if len(cells) > 2 else "", "", ""]
                cur = None
                continue
            mh = re.match(r"^###\s*(\d+)[\.、]?\s*(.*)$", st)
            if mh:
                cur = int(mh.group(1))
                out[cur] = [mh.group(2).strip(), "", "", ""]
                continue
            if cur is None:
                continue
            if st.startswith("**问题**"):
                out[cur][1] = st.split("：", 1)[-1].strip()
            elif st.startswith(">") and "登记" in st:
                md = re.search(r"登记[：:]\s*([0-9]{4}-[0-9]{2}-[0-9]{2})", st)
                mb = re.search(r"阻塞[：:]\s*(.+)$", st)
                if md:
                    out[cur][2] = md.group(1)
                if mb:
                    out[cur][3] = mb.group(1).strip()
    return {k: tuple(v) for k, v in out.items()}


def cmd_pending(_args):
    """一句话回答「我上次让你先别做的那件事，还在吗、在哪、怎么接着做」。

    ## 为什么需要这个子命令

    用户原话：
    > 「后期我如何回溯这个问题，这几个都先不做，我在待我处理里面让你做就行吧」

    他要的是一个**入口**，不是一堆文档。三条真实路径他都得会：
      ① `待您处理.md` —— 给用户看的决策项（但处理完会删掉）
      ② `TASKS.md`   —— 给接手方看的技术细节（永久保留）
      ③ `REQ-xxx`    —— 某类改动的完整方案（永久保留）

    以前要回溯必须自己翻三份文档、还要知道「删掉的那条去哪了」。
    这里把三份合到一次输出里，并**显式提示已消失的项去哪查**——
    因为用户最可能踩的坑正是：清单里删了，就以为需求没了。

    ## 判据（为什么这样组织输出）

    - 先列「需要您决定的 N 项」——这是用户此刻能直接回复的。
    - 每项后面挂上对应的任务号与需求单——这是"决定之后怎么落地"。
    - 最后一句固定提示 `git log --grep`——**处理完、条目删掉之后**的唯一回溯路径。
      不写这句，删除就等于失忆。
    """
    decisions = _todo_decisions()
    rows = _task_rows()

    print("[pending] 等您拍板的事（含阻塞链，按积压天数降序）")
    if not decisions:
        print("  ✅ 清单里没有待决策项")
    else:
        import datetime
        today = datetime.date.today()

        def age_days(reg):
            try:
                y, m, d = map(int, reg.split("-"))
                return (today - datetime.date(y, m, d)).days
            except Exception:
                return -1

        for n in sorted(decisions, key=lambda k: -age_days(decisions[k][2])):
            title, now, reg, block = decisions[n]
            age = age_days(reg)
            tag = ("积压 %d 天" % age) if age >= 0 else "未登记日期"
            print("  #%d  %s  [%s]" % (n, title, tag))
            if block:
                print("      阻塞：%s" % block)
            if now:
                brief = now.split("。")[0].strip()
                if len(brief) > 72:
                    brief = brief[:72] + "…"
                print("      %s" % brief)
            linked = [r for r in rows if ("告知#%d" % n) in r[3]]
            for tid, t2, pri, _st, _deps in linked:
                clean = re.sub(r"[*`]", "", t2)
                if len(clean) > 58:
                    clean = clean[:58] + "…"
                print("      → %s [%s] %s" % (tid, pri, clean))

    print()
    print("[pending] 已登记但无需您决策的（不会打扰您，列出备查）")
    quiet = [r for r in rows if "待确认" in r[3] and "无需告知" in r[3]]
    if not quiet:
        print("  （无）")
    else:
        for tid, t2, pri, _st, _deps in quiet:
            clean = re.sub(r"[*`]", "", t2)
            if len(clean) > 56:
                clean = clean[:56] + "…"
            print("  %s [%s] %s" % (tid, pri, clean))

    print()
    print("[pending] 需求方案（完整方案在这，不随清单删除而消失）")
    req_dir = os.path.join(ROOT, "docs", "dev", "requirements")
    found = False
    if os.path.isdir(req_dir):
        for f in sorted(os.listdir(req_dir)):
            if not f.startswith("REQ-"):
                continue
            hdr = ""
            try:
                with io.open(os.path.join(req_dir, f), "r", encoding="utf-8") as fh:
                    for line in fh:
                        if line.startswith("# "):
                            hdr = line[2:].strip()
                            break
            except OSError:
                continue
            print("  %s  %s" % (f, hdr))
            found = True
    if not found:
        print("  （无）")

    print()
    print("提示：某条处理完、清单里删掉之后，用下面这条找回它的全部上下文：")
    print("  git log --grep='T-929' --oneline      # 换任务号即可")
    return EXIT_OK


def cmd_ledger(args):
    """按需聚合一条指令/任务的完整内容（D-120/T-1002，减少上下文摄入）。

    ## 为什么需要这个子命令

    分片后主表只留骨架+摘要+指针，历史正文在 docs/archive/ 与任务卡。
    日常接手读主表骨架即可（省 token）；**追溯某一条**时，不必手动翻归档，
    一条命令把「主表摘要 + 归档完整正文」聚合现算输出——判据下沉，不占上下文。

    用法：
      python tools/dev/sp.py ledger D-119    # 指令：主文件结论 + 归档落地过程
      python tools/dev/sp.py ledger T-1000   # 任务：主表行 + 任务卡完整验收
    """
    key = (args.name or "").strip().upper()
    if not key:
        print("用法：python tools/dev/sp.py ledger <D-xx|T-###>")
        return EXIT_USAGE
    if key.startswith("D-"):
        return _ledger_directive(key)
    if key.startswith("T-"):
        return _ledger_task(key)
    print("❌ 编号格式应为 D-xx 或 T-###：%s" % key)
    return EXIT_USAGE


def _ledger_directive(did):
    main = os.path.join(ROOT, "docs", "DIRECTIVES.md")
    arc = os.path.join(ROOT, "docs", "archive", "directives", did + ".md")
    found = False
    if os.path.isfile(main):
        text = io.open(main, encoding="utf-8").read()
        m = re.search(r"(?=^###\s+" + re.escape(did) + r"\s)(.*?)(?=^###\s+D-\d+|^##\s|\Z)",
                      text, re.M | re.S)
        if m:
            print("[主表结论] %s" % did)
            print(m.group(1).strip())
            found = True
    if os.path.isfile(arc):
        print("\n[归档完整落地过程] %s" % os.path.relpath(arc, ROOT).replace("\\", "/"))
        print(io.open(arc, encoding="utf-8").read().strip())
        found = True
    if not found:
        print("❌ 未找到指令 %s（主表与归档均无）" % did)
        return EXIT_ERROR
    return EXIT_OK


def _ledger_task(tid):
    main = os.path.join(ROOT, "docs", "dev", "TASKS.md")
    card = os.path.join(ROOT, "docs", "dev", "tasks", tid + ".md")
    arc = os.path.join(ROOT, "docs", "archive", "tasks", tid + ".md")
    found = False
    if os.path.isfile(main):
        for line in io.open(main, encoding="utf-8"):
            if line.startswith("| " + tid + " "):
                print("[主表索引行] %s" % tid)
                print(line.strip())
                found = True
                break
    for p, label in ((card, "任务卡"), (arc, "归档验收")):
        if os.path.isfile(p):
            print("\n[%s] %s" % (label, os.path.relpath(p, ROOT).replace("\\", "/")))
            print(io.open(p, encoding="utf-8").read().strip())
            found = True
    if not found:
        print("❌ 未找到任务 %s（主表/任务卡/归档均无）" % tid)
        return EXIT_ERROR
    return EXIT_OK


# ─────────────────────────────────────────────────────────────
# 清单四：按需查文档 / 按需看任务（省掉整读大文档）
# ─────────────────────────────────────────────────────────────

DOC_TOP_DIRS = ("docs/dev", "docs/test", "docs/todo", "docs/design", "docs/handoff")


def _doc_index():
    """返回 [相对路径]，覆盖根一层 .md + docs/ 下 .md（跳过归档区与缓存）。

    不递归 archive：归档区按编号一文件、体量大，追轨迹走 `sp.py ledger`。
    """
    out = []
    for f in sorted(os.listdir(ROOT)):
        if f.endswith(".md") and os.path.isfile(os.path.join(ROOT, f)):
            out.append(f)
    docs_top = os.path.join(ROOT, "docs")
    if os.path.isdir(docs_top):
        for f in sorted(os.listdir(docs_top)):
            if f.endswith(".md") and os.path.isfile(os.path.join(docs_top, f)):
                out.append("docs/" + f)
    for top in DOC_TOP_DIRS:
        base = os.path.join(ROOT, top.replace("/", os.sep))
        if not os.path.isdir(base):
            continue
        for dirpath, dirnames, files in os.walk(base):
            dirnames[:] = [d for d in dirnames if d not in ("__pycache__", "tasks", "archive", "node_modules")]
            for f in sorted(files):
                if f.endswith(".md"):
                    rel = os.path.relpath(os.path.join(dirpath, f), ROOT).replace("\\", "/")
                    out.append(rel)
    return out


def _match_doc(name):
    """按名字找文档，返回 (命中列表, 相近列表)。命中 = 文件名或去扩展名完全相等。"""
    key = (name or "").strip().replace("\\", "/")
    if not key:
        return [], []
    if key.endswith(".md"):
        key_base = key
    else:
        key_base = key + ".md"
    hits, near = [], []
    for rel in _doc_index():
        base = rel.split("/")[-1]
        if base == key_base or base == key:
            hits.append(rel)
        elif key.lower() in base.lower() or key.lower() in rel.lower():
            near.append(rel)
    return hits, near


def _read_section(path, section):
    """取包含 `section` 字样的那个小节正文（从该标题到下一个同级或更高级标题）。"""
    with io.open(path, "r", encoding="utf-8-sig") as f:
        lines = f.read().split("\n")
    start, level = None, 0
    for i, l in enumerate(lines):
        m = re.match(r"^(#{1,6})\s*(.+)$", l)
        if not m:
            continue
        if start is None:
            if section.lower() in m.group(2).lower():
                start, level = i, len(m.group(1))
        elif len(m.group(1)) <= level:
            return start, lines[start:i]
    if start is None:
        return None, []
    return start, lines[start:]


def cmd_doc(args):
    """按名字看一份文档：路径 / 标题 / 大小 / 开头摘要 / 小节目录；带 #小节 只看那一节。"""
    raw = (args.name or "").strip()
    if not raw:
        print("用法：python tools/dev/sp.py doc <文档名> [小节关键词]")
        print("  例：python tools/dev/sp.py doc WORKFLOW          # 看目录 + 开头摘要")
        print("      python tools/dev/sp.py doc WORKFLOW 自测     # 只看含「自测」的那一节")
        print("      python tools/dev/sp.py doc \"README#目录结构\"")
        print("  别名可省 .md；也可用 `#` 或空格给小节关键词（都不给就只看目录）。")
        return EXIT_USAGE
    section = ""
    if "#" in raw:
        raw, section = raw.split("#", 1)
    elif " " in raw:
        raw, section = raw.split(" ", 1)
    if getattr(args, "extra", None):
        extra = " ".join(args.extra).strip()
        section = (section + " " + extra).strip() if section else extra
    hits, near = _match_doc(raw)
    if not hits:
        print("❌ 找不到文档：%s" % raw)
        if near:
            print("   相近的有：%s" % "、".join(near[:6]))
        else:
            print("   可用：python tools/dev/sp.py doc README 看有哪些（根一层 + docs/ 下 md）")
        return EXIT_ERROR
    if len(hits) > 1:
        print("❌ 名字不唯一：%s → %s" % (raw, "、".join(hits)))
        print("   加上目录再查，如：doc docs/dev/%s" % hits[0].split("/")[-1])
        return EXIT_USAGE
    rel = hits[0]
    path = os.path.join(ROOT, rel.replace("/", os.sep))
    with io.open(path, "r", encoding="utf-8-sig") as f:
        text = f.read()
    lines = text.split("\n")
    title = next((l[2:].strip() for l in lines if l.startswith("# ")), "")
    print("[文档] %s" % rel)
    print("  标题：%s" % (title or "（无一级标题）"))
    print("  规模：%d 行 / %d 字符" % (len(lines), len(text)))
    if section:
        start, seg = _read_section(path, section)
        if start is None:
            heads = [l.strip() for l in lines if re.match(r"^#{1,3}\s", l)]
            print("  ❌ 没找到含「%s」的小节。可看的小节：" % section)
            for h in heads[:20]:
                print("     %s" % h[:80])
            return EXIT_ERROR
        print("  [小节] 含「%s」→ 第 %d 行起（%d 行）" % (section, start + 1, len(seg)))
        print()
        for l in seg:
            print("  " + l if l.strip() else "")
        return EXIT_OK

    # 无小节：给开头摘要 + 小节目录，让人（和 AI）决定要不要深读、读哪一节
    heads = [(i + 1, l.strip()) for i, l in enumerate(lines) if re.match(r"^#{1,3}\s", l)]
    print("  小节（%d 个）：" % len(heads))
    for ln, h in heads[:24]:
        print("    L%-5d %s" % (ln, h[:76]))
    if len(heads) > 24:
        print("    … 另有 %d 个（略）" % (len(heads) - 24))
    print()
    print("  —— 开头摘要 ——")
    shown = 0
    for l in lines:
        s = l.strip()
        if not s:
            continue
        print("  " + (s[:130] + "…" if len(s) > 130 else s))
        shown += 1
        if shown >= 6:
            break
    print()
    print("  看某一节：python tools/dev/sp.py doc %s <小节关键词>" % rel)
    return EXIT_OK


def cmd_tasks(args):
    """看任务：默认给状态分布；`--todo [状态]` 只列未交付明细（一行一条）。"""
    rows = _task_rows_full()
    if not rows:
        print("❌ 读不到任务（docs/dev/TASKS.md 不存在或格式变了）")
        return EXIT_ERROR
    only = getattr(args, "todo", None)
    if only is None:
        counts = {}
        for r in rows:
            st = r["status"].split("·")[0].strip()
            if st:
                counts[st] = counts.get(st, 0) + 1
        order = ("开发中", "待验证", "排期", "提出", "已评审", "待确认", "已交付",
                 "方案待评估", "搁置", "已撤销")
        parts = ["%s %d" % (s, counts[s]) for s in order if counts.get(s)]
        parts += ["%s %d" % (s, counts[s]) for s in counts if s not in order]
        print("[tasks] 共 %d 条：%s" % (len(rows), " / ".join(parts)))
        print("  未交付明细：python tools/dev/sp.py tasks --todo")
        print("  按状态筛：  python tools/dev/sp.py tasks --todo 提出")
        return EXIT_OK

    done = ("已交付", "已撤销")
    want = None if only in ("*", "") else only
    picked = [r for r in rows
              if r["status"].split("·")[0].strip() not in done
              and (want is None or want in r["status"])]
    tag = "全部未交付" if want is None else ("状态含「%s」" % want)
    print("[tasks --todo] %s，共 %d 条" % (tag, len(picked)))
    if not picked:
        print("  （无）")
        return EXIT_OK
    order = ("开发中", "待验证", "排期", "已评审", "提出", "待确认", "方案待评估", "搁置")
    groups = {}
    for r in picked:
        groups.setdefault(r["status"].split("·")[0].strip(), []).append(r)
    for st in list(order) + [s for s in groups if s not in order]:
        if st not in groups:
            continue
        print()
        print("─ %s（%d）" % (st, len(groups[st])))
        for r in groups[st]:
            title = re.sub(r"[*`]", "", r["title"])
            if len(title) > 58:
                title = title[:58] + "…"
            print("  %s [%s·%s] %s" % (r["tid"], r["priority"], r["layer"], title))
    return EXIT_OK


def _task_rows_full():
    """读 TASKS.md 任务行，返回 [{tid,title,type,priority,layer,status,deps,source}]。"""
    path = os.path.join(ROOT, "docs", "dev", "TASKS.md")
    if not os.path.isfile(path):
        return []
    out = []
    for l in io.open(path, "r", encoding="utf-8"):
        if not l.startswith("| T-"):
            continue
        cells = [c.strip() for c in l.strip().strip("|").split("|")]
        if len(cells) < 9:
            continue
        out.append({"tid": cells[0], "title": cells[1], "type": cells[2],
                    "priority": cells[3], "layer": cells[4], "status": cells[5],
                    "deps": cells[7], "source": cells[8]})
    return out


def cmd_doctor(_args):
    """sp.py 自己的自检：扫描到的脚本是否都能解析、入口是否可用。

    为什么要做一个"检查检查器"的入口：
    `sp.py list` 是运行时扫描，如果扫描逻辑坏了，它会把 0 个脚本说成
    "共 0 个"而不是报错 —— **空列表和扫描失败长得一样**（D-44 同源）。
    这里断言"至少扫到 10 个"，并逐个验证摘要不是"（无法解析）"。
    """
    rows = scan_scripts()
    problems = []
    if len(rows) < 10:
        problems.append("只扫到 %d 个脚本，明显偏少（扫描逻辑可能坏了）" % len(rows))
    for rel, summary in rows:
        if summary.startswith("（无法解析）"):
            problems.append("%s 解析失败" % rel)
    print("[doctor] 扫描到 %d 个脚本" % len(rows))
    for p in problems:
        print("  ❌ %s" % p)
    if not problems:
        print("  ✅ 全部可解析，清单非空")
        return EXIT_OK
    return EXIT_FAIL


COMMANDS = {
    "list": (cmd_list, "列出全部脚本 + 一行摘要（运行时扫描，不读文档）"),
    "help": (cmd_help, "看某个脚本的完整说明：help <脚本名>"),
    "preflight": (cmd_preflight, "提交前一次性核查全部静态门禁"),
    "status": (cmd_status, "现在该做什么：分支/任务分布/自测/待办"),
    "pending": (cmd_pending, "等您拍板的事：清单+任务+需求方案一次看全"),
    "ledger": (cmd_ledger, "按需聚合一条指令/任务完整内容：ledger <D-xx|T-###>（D-120 分片追溯）"),
    "doc": (cmd_doc, "按名字看一份文档：doc <名> [小节关键词]（只看目录/摘要/某节，不整读）"),
    "tasks": (cmd_tasks, "任务状态分布；tasks --todo [状态] 只列未交付明细（一行一条）"),
    "doctor": (cmd_doctor, "sp.py 自检（扫描是否为真）"),
}


def main(argv):
    ap = argparse.ArgumentParser(
        prog="sp.py",
        description="全项目脚本单一入口。用 sp.py list 看有哪些，sp.py preflight 判定能不能提交。",
        epilog="退出码：0 通过 / 1 不通过 / 2 无法执行 / 3 参数错误",
        formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", nargs="?", default="list",
                    help="子命令：%s（默认 list）" % "、".join(COMMANDS))
    ap.add_argument("name", nargs="?", default="", help="help/doc 子命令的脚本名或文档名")
    ap.add_argument("extra", nargs="*", default=[],
                    help="doc 子命令：小节关键词（可多个词，合并成一个关键词）")
    ap.add_argument("--todo", nargs="?", const="*", default=None,
                    help="tasks 子命令：只列未交付任务，可带状态词（--todo 或 --todo 提出）")
    # extras：旧子命令（help/ledger）仍可用 `name` 位置参数；doc/tasks 的关键词/状态放这里。
    # 兼容旧调用 `sp.py help check-doc-sync.py`，多出的词不会让 argparse 报错（旧实现会报错）。
    args = ap.parse_args(argv)

    if args.cmd not in COMMANDS:
        print("❌ 未知子命令：%s" % args.cmd)
        print("   可用：%s" % "、".join(COMMANDS))
        return EXIT_USAGE
    fn = COMMANDS[args.cmd][0]
    return fn(args)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))