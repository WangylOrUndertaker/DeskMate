#!/usr/bin/env python3
"""文档里点名的**文件名**必须真的存在（T-293）。

与 audit-doc-refs.py 的分工：
  audit 是**探索性**的——列出所有引用，供人判断"这条还算不算现状"；
  本脚本是**门禁性**的——只查一类不可能有歧义的事：文档里写了 `Xxx.qml` /
  `xxx.py` / `xxx.ps1` / `xxx.h` / `xxx.cpp`，那么**这个名字在仓库里必须能找到**。

为什么单挑这几类扩展名：
  · 文档里提到 `TASKS.md` 可能只是"任务表"的口语指代，允许不带目录；
  · 但 `NotificationBubble.qml` `IPanelProvider` 这种**代码实体名**一旦写错，
    读者会去找一个不存在的文件，然后怀疑自己环境坏了——
    T-292 就抓到两条：`ARCHITECTURE.md` 举例 `NotificationBubble.qml`
    （从未存在）和 `IPanelProvider`（从未存在），而这两条正在"新增组件/
    新增扩展点"的**操作指引**里，会直接把后来者带偏。

白名单：明确标注为已删除的行（含「已删除/已删/已归档/不存在/无触发点」等词）
不报——那是历史记录，本来就该提到不存在的名字。

⚠ 2026-12-15 补：**必须同时扫描 fenced code block 里的裸路径**（T-916）。
原先只用 `` `...` `` 反引号匹配，而文档里最容易失效的恰恰是**命令代码块**：

    python tools/dev/check-selftest-restore.py     # ← 裸写，无反引号

这个脚本已随宠物形态删除，而 `AI_WORK_GUIDE` 仍在教用户运行它，
`check-doc-file-names.py` 却报「全部通过」——**因为它根本没看代码块**。
读者照着做会得到"找不到文件"，然后怀疑自己环境坏了。

判据教训：**一个只覆盖"部分写法"的检查，比没有检查更危险**，
因为它给出的绿灯会被当成"整类问题都查过了"。

用法：python tools/dev/check-doc-file-names.py [--fix-hint]
退出码：0 = 全部可解析；1 = 有文档点名了不存在的文件
"""
import os
import re
import sys
import argparse

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SKIP_DIRS = {".git", ".workbuddy", "build-ninja", "build-debug", "build-vs",
             "__pycache__", "dist", "node_modules"}

# 只查这些扩展名——它们指向"仓库内的具体代码/脚本/资源实体"
EXT = ("qml", "cpp", "h", "py", "ps1", "sh", "qrc", "iss", "rc", "ico", "png", "gif")
NAME_RE = re.compile(r"`([A-Za-z0-9_./\\-]+\.(?:" + "|".join(EXT) + r"))`")

# 代码块里的**裸路径**（无反引号）——形如 `python tools\dev\xxx.py`、
# `.\tools\dev\selftest.ps1`、`-File ui/qml/MainWindow.qml`。
# 判据：以「路径分隔符 + 文件名 + 已知扩展名」结尾，且前面不是网址。
BARE_RE = re.compile(
    r"(?<![/\w.-])((?:[A-Za-z0-9_.-]+[/\\])+[A-Za-z0-9_.-]+\.(?:"
    + "|".join(EXT) + r"))\b")
# fenced code block 的边界（三个反引号或三个波浪号）
FENCE_RE = re.compile(r"^\s*(```|~~~)")

# 占位符 / 构建产物：文档里**故意**这么写的，不查
PLACEHOLDER = re.compile(
    r"^(?:Xxx|XxxX|xxx|Your|Some|Foo|Bar|My)\w*"      # XxxPage.qml 之类的教学占位
    r"|^build-(?:ninja|debug|vs)/"                      # 构建产物，由 CMake 生成
)
HISTORY_HINT = ("已删除", "已删", "已归档", "已失效", "不再适用", "无触发点",
                "已随", "已不存在", "不存在", "0 命中", "零调用", "已改名",
                "当时", "历史上", "原先", "旧名", "已废弃", "改名", "→",
                "git mv", "迁移", "替换为", "改为")

# 台账类文档：它们按设计就是**逐条记录"那一轮改了什么"**，写到当时的文件名
# 是本职，不是错误。例如 TASKS.md 的 T-216 写「新增 PetSwitch/PetField」，
# 而 T-288 把这几个 `git mv` 去掉了 Pet 前缀——这条记录仍然准确，
# 因为它描述的是 T-216 那一轮。要它们每条都标注一遍"现已改名"只会把台账写烂。
LEDGER_DOCS = ("docs/dev/TASKS.md", "docs/DIRECTIVES.md", "docs/test/DELIVERY.md",
               "docs/test/TESTING.md", "docs/dev/PLAN-", "docs/dev/requirements/",
               "docs/handoff/", "docs/design/UI-DESIGN-SPEC.md",
               "docs/dev/IMPLICIT-CONTRACTS.md",
               # D-120/T-1002：归档与任务卡是台账延伸，记录历史文件名是本职（同台账豁免）
               "docs/archive/", "docs/dev/tasks/")


def read(p):
    with open(p, encoding="utf-8", errors="replace") as f:
        return f.read()


def index_repo_names():
    """仓库里所有文件名（含相对路径），用于"这个名字存在吗"的判断。"""
    names = set()
    paths = set()
    for dirpath, dirnames, filenames in os.walk(ROOT):
        dirnames[:] = [d for d in dirnames if d not in SKIP_DIRS]
        for fn in filenames:
            names.add(fn)
            paths.add(os.path.relpath(os.path.join(dirpath, fn), ROOT).replace(os.sep, "/"))
    return names, paths


def main():
    ap = argparse.ArgumentParser(description="文档点名的文件名必须存在")
    ap.add_argument("root", nargs="?", default=ROOT)
    args = ap.parse_args()
    root = os.path.normpath(args.root)

    names, paths = index_repo_names()
    errors = []
    checked = 0
    docs = []
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = [d for d in dirnames if d not in SKIP_DIRS]
        for fn in sorted(filenames):
            if fn.endswith(".md"):
                docs.append(os.path.join(dirpath, fn))

    for doc in sorted(docs):
        rel = os.path.relpath(doc, root).replace(os.sep, "/")
        # 台账 / 需求单 / 交接书整份豁免：它们的职责就是记录"那一轮改了什么"，
        # 写到当时的文件名是本职（TASKS 的 T-216 写 PetSwitch，T-288 才改名）。
        # 在这类文档上强求"只出现现役文件名"会让历史记录失真——比漏报更糟。
        if any(rel.startswith(p) for p in LEDGER_DOCS):
            continue
        in_fence = False
        for ln, line in enumerate(read(doc).split("\n"), 1):
            # 先更新代码块状态：围栏行本身不参与匹配（```powershell 里没有文件名）
            if FENCE_RE.match(line):
                in_fence = not in_fence
                continue
            if any(h in line for h in HISTORY_HINT):
                continue          # 已标注历史，允许提到不存在的名字
            # ① 反引号包裹（任意位置）
            spans = [(m.group(1).strip(), m.start()) for m in NAME_RE.finditer(line)]
            # ② 代码块内的裸路径（T-916）。只扫代码块——正文里的裸路径
            #    多是"某目录/某文件"的泛指，误报率高且没有修复价值。
            if in_fence:
                spans += [(m.group(1).strip(), m.start()) for m in BARE_RE.finditer(line)]
            for tok, _pos in spans:
                if tok.startswith(("http://", "https://")):
                    continue
                if PLACEHOLDER.match(tok):
                    continue
                checked += 1
                base = tok.replace("\\", "/").rsplit("/", 1)[-1]
                if base in names:
                    continue
                # 带目录的写法：整个相对路径也要在仓库里
                if "/" in tok or "\\" in tok:
                    t = tok.replace("\\", "/").lstrip("./")
                    if t in paths or any(p.endswith("/" + t) for p in paths):
                        continue
                    # 允许 `a.h/.cpp` 这类缩写：逐个拆
                    if re.search(r"\.\w+/\.", tok):
                        continue
                errors.append((rel, ln, tok))

    print(f"[文档文件名] 检查 {len(docs)} 份 md，共 {checked} 处文件名引用")
    if errors:
        # 同一文件名在多份文档重复出现时按"名字"聚合，避免刷屏
        agg = {}
        for rel, ln, tok in errors:
            agg.setdefault(tok, []).append(f"{rel}:{ln}")
        for tok in sorted(agg):
            locs = agg[tok]
            print(f"  ❌ {tok}  —— 仓库里没有这个文件（{len(locs)} 处）")
            for loc in locs[:6]:
                print(f"       {loc}")
            if len(locs) > 6:
                print(f"       …… 还有 {len(locs)-6} 处")
        print(f"\n❌ {len(agg)} 个文件名在文档里被点名但仓库中不存在")
        print("   修法：改成真实文件名，或在那一行标注「已删除」（历史记录允许提到旧名）")
        return 1
    print("  ✅ 文档点名的所有文件名均可在仓库中找到")
    return 0


if __name__ == "__main__":
    sys.exit(main())