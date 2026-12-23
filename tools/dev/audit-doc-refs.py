#!/usr/bin/env python3
"""全仓文档一致性审计探针（T-293）。

为什么要有这个脚本（T-292 的教训）：
  用户连续两轮指出同一个问题的不同侧面——
    第一次：「功能介绍.html 就是旧的，你都检查一遍」
    第二次：「README 里面不要有旧的图片残留，你都检查一遍」
  两次我的做法都是**凭印象抽查**，查完就报「已全量核对」，然后被下一处打回。
  根因不是我不仔细，是**抽查本身就是错的方法**：44 份文档、几百个引用，
  靠注意力去覆盖必然漏。

  所以这一步不修任何东西，只做一件事：**把"文档提到了什么"机械列出来，
  再逐条问"这个东西现在还在吗"**。修不修是下一步的事，先让缺口无处可藏。

检查的 6 类引用（都是可以被机器判定的，不需要理解语义）：
  [1] 反引号里的**文件路径**          —— 路径不存在 = 文档在描述幽灵
  [2] 反引号里的**代码标识符**        —— 全仓 grep 不到 = 名字写错或已删
  [3] **图片引用** ![]()              —— 已由 check-doc-sync [11] 覆盖，这里复核
  [4] **旧品牌名**                    —— 灵宠 / SpiritPet / spiritpet
  [5] **旧断言编号**                  —— E<n> 超过当前上界
  [6] **旧形态词**                    —— 宠物/皮肤/拖动/气泡窗口 等，需人看上下文

用法：
  python tools/dev/audit-doc-refs.py            # 全量报告
  python tools/dev/audit-doc-refs.py --brief    # 只打汇总数字
  python tools/dev/audit-doc-refs.py --kind 1   # 只查某一类

退出码：0 = 无高危发现；1 = 有高危（路径不存在 / 旧品牌名 / 越界断言）
"""
import os
import re
import sys
import json
import argparse

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "lib"))
from repokit import ROOT, read

SKIP_DIRS = {".git", ".workbuddy", "build-ninja", "build-debug", "build-vs",
             "__pycache__", "dist", "node_modules"}

# 反引号内容：`xxx`
BACKTICK_RE = re.compile(r"`([^`\n]{1,120})`")
IMG_RE = re.compile(r"!\[[^\]]*\]\(([^)\s]+)")

# 判断"像路径"：必须带目录分隔符，且有扩展名；或者指向已知顶层目录。
# 踩过的坑：第一版把裸文件名（`TASKS.md` `sync-github.ps1`）也算路径，
# 于是 1061 处"路径不存在"里绝大部分是**正常的文件名简写**——
# 文档里写 `TASKS.md` 指的是"任务表"，不是"当前目录下的 TASKS.md"。
# 误报多到没人会读，审计就等于没做。所以只认**带目录的路径**。
PATHY_RE = re.compile(
    r"^(?:[\w.-]+/)+[\w.-]+\.(?:cpp|h|qml|qrc|py|ps1|sh|md|json|iss|ico|png|txt|cmake|rc|gif|js|ts)$",
    re.I)
DIRPATH_RE = re.compile(
    r"^(?:app|core|platform|interfaces|integration|features|ui|installer|dist|tools|docs|build-ninja)"
    r"(?:/[\w./\\-]*)?$")
# 目录本身（不带扩展名）也常在文档里被引用，如 `core/AppShell.h` 已覆盖，但
# `features/workbuddy/` 这种以斜杠结尾的目录也得认
ENDIR_RE = re.compile(r"^(?:[\w.-]+/)+$")

# 判断"像代码标识符"：CamelCase 或 带 :: 或 带 () 尾巴，且是英文
IDENT_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*(::[A-Za-z_~][A-Za-z0-9_]*)*(\(\))?$")

# 明确的"不是代码标识符"白名单（文档里的占位/通用词）
IDENT_WHITELIST = {
    "true", "false", "null", "nullptr", "void", "int", "bool", "auto",
    "PASS", "FAIL", "OK", "TODO", "FIXME", "NOTE", "README", "md",
    "Windows", "Qt", "GitHub", "Git", "CMake", "Ninja", "MSVC", "Inno",
    "Setup", "D", "T", "E", "M", "P", "Q", "A", "B", "C", "c", "x", "y", "z",
    "n", "i", "j", "k", "s", "v", "w", "h", "fn", "id", "on", "off",
}

OLD_BRANDS = ["灵宠", "SpiritPet", "spiritpet", "SPIRITPET"]
# 宠物形态词：出现不一定是错（历史记录里合法），但必须人看
PET_WORDS = ["PetEngine", "PetView", "PetModel", "PetMenu", "PetIconButton",
             "PetSwitch", "PetTextButton", "PetHintIcon", "BubbleWindow",
             "ProgressBubble", "OnboardingBubble", "EmotionStateMachine",
             "petEngine", "petView", "windowDrag", "fallbackSwitch",
             "features/pet", "ui/assets/pet"]

# 文档里天然会提到旧东西的地方（历史记录 / 需求单 / 变更记录），列出但不计高危
HISTORY_HINT = ("已删除", "已删", "已归档", "已失效", "不再适用", "无触发点",
                "已随", "历史", "当时", "旧", "原", "改为", "取代", "废弃",
                "不存在", "0 命中", "零调用", "归档")


def rel(p):
    return os.path.relpath(p, ROOT).replace(os.sep, "/")


def collect_md():
    out = []
    for dirpath, dirnames, filenames in os.walk(ROOT):
        dirnames[:] = [d for d in dirnames if d not in SKIP_DIRS]
        for fn in sorted(filenames):
            if fn.endswith(".md"):
                out.append(os.path.join(dirpath, fn))
    return sorted(out)


def build_source_index():
    """全仓源码（.cpp/.h/.qml/.py/.ps1）拼成一个大文本，供标识符 grep。"""
    buf = []
    for dirpath, dirnames, filenames in os.walk(ROOT):
        dirnames[:] = [d for d in dirnames if d not in SKIP_DIRS]
        for fn in filenames:
            if fn.endswith((".cpp", ".h", ".qml", ".py", ".ps1", ".json", ".iss", ".rc", ".txt", ".qrc")):
                try:
                    buf.append(read(os.path.join(dirpath, fn), errors="replace"))
                except OSError:
                    pass
    return "\n".join(buf)


def current_assert_max():
    """当前断言上界：数 app/main.cpp 里 check(<n>, ...) 的最大编号。

    踩过的坑：第一版用 `"E(\\d+)` 找带引号的编号，结果只匹配到
    `"E1 未 PASS"` 这句错误提示里的 E1，把上界算成 **E1**——
    于是全仓 419 处合法引用被报成"越界"。判据取错会把审计变成噪音源。
    """
    p = os.path.join(ROOT, "app", "main.cpp")
    if not os.path.isfile(p):
        return 0
    nums = [int(m) for m in re.findall(r"\bcheck\(\s*(\d+)\s*,", read(p, errors="replace"))]
    return max(nums) if nums else 0


def main():
    ap = argparse.ArgumentParser(description="全仓文档引用一致性审计（只读，不修）")
    ap.add_argument("root", nargs="?", default=ROOT)
    ap.add_argument("--brief", action="store_true", help="只打汇总数字")
    ap.add_argument("--kind", default="", help="只查某几类，逗号分隔，如 1,2,4")
    args = ap.parse_args()

    kinds = set(args.kind.split(",")) if args.kind else {"1", "2", "3", "4", "5", "6"}
    docs = collect_md()
    src = build_source_index()
    emax = current_assert_max()

    findings = {k: [] for k in "123456"}

    for doc in docs:
        text = read(doc, errors="replace")
        r = rel(doc)
        base = os.path.dirname(doc)
        lines = text.split("\n")

        for ln, line in enumerate(lines, 1):
            is_history_line = any(h in line for h in HISTORY_HINT)
            is_in_history_dir = "/handoff/" in r or "/requirements/" in r or r.endswith("DELIVERY.md") or r.endswith("TASKS.md") or r.endswith("DIRECTIVES.md")

            # ---- [1] 反引号里的文件路径 ----
            if "1" in kinds:
                for m in BACKTICK_RE.finditer(line):
                    tok = m.group(1).strip()
                    if tok.startswith(("http://", "https://", "#")):
                        continue
                    looks = (bool(PATHY_RE.match(tok))
                             or bool(DIRPATH_RE.match(tok))
                             or bool(ENDIR_RE.match(tok)))
                    if not looks:
                        continue
                    # 文档里的路径通常从**仓库根**算，不是从 md 所在目录算
                    # （`docs/dev/TASKS.md` 里写 `app/main.cpp` 指根目录的那个）。
                    # 先按根解析，再退回 md 目录——反了会产生大量假阳性。
                    cand = os.path.normpath(os.path.join(ROOT, tok))
                    if os.path.exists(cand):
                        continue
                    cand2 = os.path.normpath(os.path.join(base, tok))
                    if os.path.exists(cand2):
                        continue
                    findings["1"].append((r, ln, tok, is_history_line))

            # ---- [2] 反引号里的代码标识符 ----
            if "2" in kinds:
                for m in BACKTICK_RE.finditer(line):
                    tok = m.group(1).strip()
                    if not IDENT_RE.match(tok):
                        continue
                    bare = tok.replace("()", "").split("::")[-1]
                    if bare in IDENT_WHITELIST or len(bare) < 4:
                        continue
                    # 只有像标识符的才查（首字母大写 或 含下划线 或 有 ::）
                    if not (bare[0].isupper() or "_" in bare or "::" in tok):
                        continue
                    if bare in src:
                        continue
                    findings["2"].append((r, ln, tok, is_history_line))

            # ---- [3] 图片 ----
            if "3" in kinds:
                for src_img in IMG_RE.findall(line):
                    if src_img.startswith(("http://", "https://", "data:", "#")):
                        continue
                    cand = os.path.normpath(os.path.join(base, src_img.split("#")[0]))
                    if not os.path.exists(cand):
                        findings["3"].append((r, ln, src_img, is_history_line))

            # ---- [4] 旧品牌名 ----
            if "4" in kinds:
                for b in OLD_BRANDS:
                    if b in line:
                        findings["4"].append((r, ln, b, is_history_line))

            # ---- [5] 越界断言编号 ----
            if "5" in kinds:
                spans = re.findall(r"E(\d+)\s*[~～-]\s*E(\d+)", line)
                for lo, hi in spans:
                    if int(hi) > emax:
                        findings["5"].append((r, ln, f"E{lo}~E{hi}", is_history_line))
                stripped = re.sub(r"E\d+\s*[~～-]\s*E\d+", " ", line)
                for n in re.findall(r"\bE(\d+)\b", stripped):
                    if int(n) > emax:
                        findings["5"].append((r, ln, f"E{n}", is_history_line))

            # ---- [6] 旧形态词 ----
            if "6" in kinds:
                for w in PET_WORDS:
                    if w in line:
                        findings["6"].append((r, ln, w, is_history_line))

    # ---------- 报告 ----------
    TITLES = {
        "1": "[1] 反引号里的文件路径——路径不存在 = 文档在描述已不存在的东西",
        "2": "[2] 反引号里的代码标识符——全仓 grep 不到 = 名字写错或已删",
        "3": "[3] 图片引用——目标不存在",
        "4": "[4] 旧品牌名（产品已于 T-287 改名 DeskMate）",
        "5": f"[5] 越界断言编号（当前上界 E{emax}）",
        "6": "[6] 旧形态词（宠物时代标识符，需看上下文判断）",
    }

    if args.brief:
        for k in "123456":
            if k not in kinds:
                continue
            tot = len(findings[k])
            hard = sum(1 for f in findings[k] if not f[3])
            print(f"  [{k}] 共 {tot:3d} 处，其中**未标注历史**的 {hard:3d} 处")
        return 0

    print(f"全仓文档引用审计　根目录：{ROOT}")
    print(f"扫描 {len(docs)} 份 Markdown，断言上界 E{emax}\n")

    hard_total = 0
    for k in "123456":
        if k not in kinds:
            continue
        items = findings[k]
        print("─" * 78)
        print(TITLES[k])
        if not items:
            print("  ✅ 无发现")
            continue
        # 分成"未标注历史"（高危）和"已标注历史"（可接受）两组
        hard = [f for f in items if not f[3]]
        soft = [f for f in items if f[3]]
        hard_total += len(hard) if k in "12345" else 0
        print(f"  共 {len(items)} 处　未标注历史 {len(hard)} 处　已标注历史 {len(soft)} 处")
        if hard:
            print("  ── 未标注历史（优先处理）──")
            for r, ln, tok, _ in hard[:60]:
                print(f"     {r}:{ln}  {tok}")
            if len(hard) > 60:
                print(f"     …… 还有 {len(hard)-60} 处")
        if soft:
            print("  ── 已标注历史（记录性质，通常无需改）──")
            for r, ln, tok, _ in soft[:20]:
                print(f"     {r}:{ln}  {tok}")
            if len(soft) > 20:
                print(f"     …… 还有 {len(soft)-20} 处")
        print()

    print("=" * 78)
    print(f"合计需处理（[1]~[5] 未标注历史）：{hard_total} 处")
    return 1 if hard_total > 0 else 0


if __name__ == "__main__":
    sys.exit(main())