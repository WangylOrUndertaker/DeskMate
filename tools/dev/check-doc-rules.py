#!/usr/bin/env python3
"""文档更新门禁（D-96 / T-979）：把用户的四条规则做成机械判据，不靠自觉。

用户原话（2026-12-17）：
  1. 凡涉及流程变更，必须同步更新 流程图/
  2. 凡涉及功能新增，必须同步更新 功能介绍.html / 需求路线图.html / README，
     这些文档**只保留结果性和当前状态描述**，不写"删除了什么功能"等历史或变更过程内容
  3. AI 交互中若出现不确定、待确认或需后续处理的问题，必须记录到 docs/todo，
     并说明问题和下一步
  4. 所有供 AI 读取或作为上下文使用的项目文档，也必须按实际变更同步更新
  每次任务完成前必须**逐项检查**并给出结果；无需更新也要写明"无需更新"及原因。

为什么必须是门禁而不是"提醒 AI 记得写"：
  本项目在文档遗漏上吃过多次亏（D-15 手写 HTML 必漏、D-45 文档重复必漂移、
  D-58 手册教的词和程序认的词不一致）。凡是靠记忆的约定，最终都会散。
  这里把四条规则里**机械可判**的部分全部脚本化，挂 pre-commit + preflight。

四项判据：
  R1 流程图：gen-flowchart.py --check 恒跑（产物必须与 STAGES 定义一致）；
            且改了流程相关文件时，流程图产物必须在本次改动里一起更新。
  R2 用户面三文档：① 禁历史/变更过程词（只写结果性与当前状态）；
            ② 新增已交付功能必须在 FEATURE_GROUPS 有对应条目（不能只做不写）。
  R3 任务卡「## 同步检查」：四项逐项结论齐全，"无需更新"必须带原因。
  R4 AI 文档：由 check-doc-sync + check-doc-facts 守；这里复核任务卡声明齐全
            与 docs/todo 的"下一步"完整性。

用法：python tools/dev/check-doc-rules.py [--staged]
  无参数：全量静态检查（禁词 + 流程图一致性 + todo 格式）
  --staged：额外做"本次改动"相关判据（流程变更联动、新功能条目、任务卡逐项）
退出码：0 全过；1 有违规；2 环境/参数问题
"""
import os
import re
import subprocess
import sys

import _cliargs

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PY = sys.executable

# ---- R2 禁词：用户面文档只写结果性与当前状态 ----
# 判据是"变更过程/历史叙述"的特征词，不是禁止一切"不"字。
# 每条都给出为什么禁：这些词把读者注意力引向"曾经怎样"，而用户要的是"现在能做什么"。
BANNED_PATTERNS = [
    (r"已删除|已删掉|整体删除了|已随宠物|随宠物删除", "叙述删除历史"),
    (r"已不存在|代码和素材都(已)?不存在|已经不做了", "叙述能力消亡"),
    (r"尚未迁入|尚未补回|待补齐|不是文档写错", "叙述迁移过程"),
    (r"已补回|已修（T-|已挂回|挂回）", "叙述修复过程"),
    (r"原来(是|三套|那套)|曾经|旧版本|旧窗口已|老版本的", "叙述历史形态"),
    (r"不再(走|支持|常驻|显示|自动)|不复存在", "叙述行为变更"),
    (r"免费通道|内置免费|备用通道", "已下线能力仍在宣传（当前无免费/备用通道）"),
    (r"此为历史记录|属历史记录|历史记录（", "正文标注历史"),
    (r"（T-\d+[^）]*）|\(T-\d+[^)]*\)", "正文夹带任务号变更叙述"),
]
# 说明：判据针对"变更过程叙述"，不是禁止一切同形词。
#   · 「整体删除」（chip 交互：整体删掉命令标签）是**当前行为**，故只禁「整体删除了」；
#   · 「旧窗口」（把已开的窗口唤到前台）指**当前存在的另一个实例**，故只禁「旧窗口已…」；
#   · 「已删除」徽章本身在 D-96 后不再渲染（render_features 跳过 gone），出现即违规。
USER_DOCS = ["功能介绍.html", "需求路线图.html", "README.md"]

# ---- R1 流程相关文件：改了这些必须一起更新流程图 ----
FLOW_SOURCES = [
    "tools/dev/gen-flowchart.py",
    "docs/dev/WORKFLOW.md",
    "docs/dev/PROCESS-CHECKLIST.md",
    "tools/dev/hooks/pre-commit",
    "tools/dev/hooks/commit-msg",
]


def read(path):
    with open(os.path.join(ROOT, path), encoding="utf-8") as f:
        return f.read()


def git(*args):
    r = subprocess.run(["git", *args], cwd=ROOT, capture_output=True, text=True,
                       encoding="utf-8", errors="replace")
    return r.stdout if r.returncode == 0 else ""


def staged_files():
    """暂存区文件列表（路径归一为 UTF-8、正斜杠）。

    坑（本轮真实踩到）：git 默认对非 ASCII 路径做**八进制转义并加双引号**
    （`"\\346\\265\\201..."`），直接拿输出去 startswith("流程图/") 永远匹配不上，
    于是"流程图明明已更新"却被判成"没更新"——门禁自己误报。
    用 `-z` 拿 NUL 分隔的原始字节路径，彻底绕开转义与引号。
    """
    r = subprocess.run(["git", "diff", "--cached", "--name-only", "-z"],
                       cwd=ROOT, capture_output=True)
    if r.returncode != 0:
        return []
    parts = r.stdout.split(b"\0")
    out = []
    for p in parts:
        if not p:
            continue
        out.append(p.decode("utf-8", errors="replace").replace("\\", "/"))
    return out


def check_r1_flowchart(errors, staged=None):
    """R1：流程图产物必须与定义一致；流程变更必须联动更新流程图。"""
    r = subprocess.run([PY, "tools/dev/gen-flowchart.py", "--check"], cwd=ROOT,
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        errors.append("R1 流程图与定义不一致 —— 跑 python tools/dev/gen-flowchart.py 重生成")
        return
    if staged is not None:
        touched_flow = [f for f in staged if f in FLOW_SOURCES]
        touched_out = [f for f in staged if f.startswith("流程图/")]
        if touched_flow and not touched_out:
            errors.append(
                f"R1 改了流程相关文件（{', '.join(touched_flow)}）但没更新 流程图/ "
                f"—— 流程变更必须同步流程图（D-96 规则1）")
    if not any(e.startswith("R1") for e in errors):
        print("  ✅ R1 流程图与定义一致" + ("，流程变更已联动" if staged is not None else ""))


def check_r2_user_docs(errors, staged=None):
    """R2：用户面三文档只写结果性与当前状态；新功能必须有条目。"""
    bad = []
    for doc in USER_DOCS:
        p = os.path.join(ROOT, doc)
        if not os.path.isfile(p):
            errors.append(f"R2 缺用户面文档：{doc}")
            continue
        text = read(doc)
        # HTML 里 <style>/<script> 不参与禁词（CSS 类名可能含 gone 等）
        if doc.endswith(".html"):
            text = re.sub(r"<style.*?</style>", "", text, flags=re.S)
            text = re.sub(r"<script.*?</script>", "", text, flags=re.S)
        for pat, why in BANNED_PATTERNS:
            for m in re.finditer(pat, text):
                seg = text[max(0, m.start() - 25):m.end() + 25].replace("\n", " ")
                bad.append(f"{doc}: 「{m.group(0)}」{why} —— …{seg}…")
    if bad:
        errors.append("R2 用户面文档含历史/变更过程内容（只写结果性与当前状态）：\n     "
                      + "\n     ".join(bad[:12]))

    # 新功能条目：TASKS 已交付行里的"功能/体验"类任务，必须在 FEATURE_GROUPS 有落点。
    # 判据用"任务卡声明的功能条目 ID"，避免脚本猜标题（猜不准会假红）。
    if staged is not None:
        card_ids = [f for f in staged if re.match(r"docs/dev/tasks/T-\d+\.md$", f)]
        gen = read("tools/dev/gen-html-docs.py")
        missing = []
        for card in card_ids:
            body = read(card)
            if "kind: feature" not in body and "类型: 功能" not in body:
                continue   # 非功能类任务不要求功能条目
            m = re.search(r"^feature_ids:\s*(.+)$", body, re.M)
            if not m:
                missing.append(f"{card} 是功能类任务但没声明 feature_ids（新功能必须有用户面功能条目）")
                continue
            for fid in re.findall(r"[A-Z]-?\d+[a-z]?", m.group(1)):
                if f'("{fid}"' not in gen:
                    missing.append(f"{card} 声明的功能条目 {fid} 不在 FEATURE_GROUPS（功能介绍.html 会漏该能力）")
        if missing:
            errors.append("R2 新功能缺用户面条目：\n     " + "\n     ".join(missing))
    if not any(e.startswith("R2") for e in errors):
        print("  ✅ R2 用户面三文档只含结果性描述" + ("，新功能条目齐全" if staged is not None else ""))


def check_r3_task_card(errors, staged=None):
    """R3：任务卡必须有「## 同步检查」四项逐项结论；无需更新须带原因。"""
    cards = []
    if staged is not None:
        cards = [f for f in staged if re.match(r"docs/dev/tasks/T-\d+\.md$", f)]
    else:
        d = os.path.join(ROOT, "docs", "dev", "tasks")
        # 全量模式只查最近一张（历史卡不追溯，避免一次性红一片）
        files = sorted((f for f in os.listdir(d) if re.match(r"T-\d+\.md$", f)),
                       key=lambda f: int(re.search(r"\d+", f).group(0)))
        if files:
            cards = [f"docs/dev/tasks/{files[-1]}"]
    required = ["流程图", "用户面文档", "todo", "AI 文档"]
    for card in cards:
        body = read(card)
        sec = re.search(r"^##\s*同步检查\s*$(.*?)(?=^##\s|\Z)", body, re.M | re.S)
        if not sec:
            errors.append(f"R3 {card} 缺「## 同步检查」小节 —— 交付前必须逐项检查四规则（D-96）")
            continue
        seg = sec.group(1)
        miss = [k for k in required if k not in seg]
        if miss:
            errors.append(f"R3 {card} 同步检查漏项：{', '.join(miss)} —— 禁止只更新部分或用笼统说明代替逐项")
        # "无需更新"必须带原因（同一行里除结论外还要有实质说明）
        for line in seg.splitlines():
            if "无需更新" in line:
                tail = line.split("无需更新", 1)[1].strip(" ：:—-")
                if len(tail) < 6:
                    errors.append(f"R3 {card} 写了「无需更新」但没给原因：{line.strip()[:60]}")
    if not any(e.startswith("R3") for e in errors):
        print("  ✅ R3 任务卡四项同步检查齐全（含无需更新的原因）")


def check_r4_todo(errors):
    """R4：docs/todo 待处理项必须写清问题与下一步。"""
    d = os.path.join(ROOT, "docs", "todo")
    if not os.path.isdir(d):
        errors.append("R4 缺 docs/todo 目录（不确定/待确认项无处记录）")
        return
    bad = []
    for fn in sorted(os.listdir(d)):
        if not fn.endswith(".md"):
            continue
        body = read(f"docs/todo/{fn}")
        # 按 ### 切条目；每条要么有"下一步"，要么有明确动作句
        blocks = re.split(r"^###\s+", body, flags=re.M)[1:]
        for b in blocks:
            title = b.split("\n", 1)[0].strip()
            if title.startswith("~~"):      # 已完成划掉的条目不要求
                continue
            if not re.search(r"下一步|怎么做|需要您|请您|等您|跑一次|发话", b):
                bad.append(f"docs/todo/{fn}「{title[:30]}」没写下一步/所需动作")
            # T-1008：决策队列量化——每个待决策项必须带登记日期+阻塞链，
            # 让"等用户"事项可一眼看清关键路径与积压时长（sp.py pending 现算天数）。
            if not re.search(r"登记[：:]\s*\d{4}-\d{2}-\d{2}", b):
                bad.append(f"docs/todo/{fn}「{title[:30]}」缺登记日期（> 登记：YYYY-MM-DD）")
            if not re.search(r"阻塞[：:]", b):
                bad.append(f"docs/todo/{fn}「{title[:30]}」缺阻塞链（> 阻塞：…）")
    if bad:
        errors.append("R4 todo 条目缺下一步：\n     " + "\n     ".join(bad))
    else:
        print("  ✅ R4 todo 条目均含问题与下一步")


def main():
    bad = _cliargs.reject_unknown(sys.argv, allow_flags=("--staged",),
                                 script_name="check-doc-rules.py", max_positional=0)
    if bad:
        return bad
    staged_mode = "--staged" in sys.argv
    staged = staged_files() if staged_mode else None
    if staged_mode and not staged:
        print("[文档规则] 暂存区为空，跳过改动相关判据")
    errors = []
    print("[文档规则] D-96 四规则检查" + ("（含本次改动）" if staged_mode else "（全量静态）"))
    check_r1_flowchart(errors, staged)
    check_r2_user_docs(errors, staged)
    check_r3_task_card(errors, staged)
    check_r4_todo(errors)
    if errors:
        print("❌ 文档更新规则未通过：")
        for e in errors:
            print(f"   - {e}")
        return 1
    print("✅ 文档更新四规则全部通过（流程图/用户面文档/todo/AI 文档）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
