# -*- coding: utf-8 -*-
"""
按改动选择测试范围（测试分级，2026-12-10 用户提出）
=================================================================
用户原话：
  "我们做功能修改后，你需要进行测试，但是全套测试流程太长了，并且功能的修正和测试
   的内容可能八竿子打不到，你有什么高见……我们尽量修改了什么内容，就测什么地方，
   然后比如我们一天，可以测一次全部功能，不要每次所有功能都测一遍。"

实测数据（据此设计，不是拍脑袋）：
  完整 selftest 链路 21.5s，其中
    · --selftest 本体          4.0s  ← E1~E20 全跑
    · check-no-console         6.2s
    · check-single-instance    5.7s
    · 构建（无改动）           3.3s
    · 三个文档/依赖检查        1.0s
  "全套"贵在**环境类**检查（合计 12s），而它们和"改了个按钮文字"毫无关系。
  T-288 步骤 3：check-selftest-restore（23s）已随皮肤/尺寸删除。

设计：三层
  L1 快速（改动相关断言）  —— 每次改完都跑，目标 < 20s
  L2 完整（E1~E17 + 环境检查）—— 每天一次 / 提交前
  L3 全量（L2 + e2e 黑盒）  —— 沙箱外，里程碑或发版前

本脚本只负责 **L1 的范围推导**：读取 git 改动文件 → 输出应该跑哪些断言。
"""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# ---------------------------------------------------------------- 映射表
# 关键词 → 断言编号。匹配的是**仓库相对路径**（含文件名）。
# 设计原则：宁可多测（保守），不可漏测。真正"什么都没碰到"的改动才会得到空集。
#
# ⚠ T-292：本表曾整表失效。宠物删除（T-288）后，这里的映射仍指向
#   core/PetEngine.cpp、ui/qml/PetView.qml、features/pet/PetModel 等**已删文件**，
#   编号也还是宠物时代的 E23/E24（现在根本不存在，E9 也已变成"非法页名被拒绝"）。
#   后果不是"少测"，是"给出错误指引"：改待办会得到"跑 E9/E24"，而 E24 不存在、
#   E9 验的是页面切换。**一条永远不命中的映射比没有映射更糟**——它看起来有覆盖。
#
#   现按 E1~E20 的真实含义重写（含义见 docs/test/TESTING.md 的断言表）：
#     E1~E5  窗口与托盘   E6~E9  页面切换
#     E10~E14 待办往返    E15~E17 提醒与通知   E18~E20 提醒真链路
#
# 另注：命中"空集"不等于不用测。ALWAYS 里的构建/退出码/无控制台三项永远要跑。
RULES = [
    # ---- 外壳：窗口、托盘、导航、待办适配、提醒出口（T-286/T-288）----
    (["core/AppShell"],                                          ["E1", "E2", "E3", "E4", "E5",
                                                                  "E6", "E7", "E8", "E9",
                                                                  "E15", "E16", "E17",
                                                                  "E18", "E19", "E20"]),
    # ---- 主窗 QML：导航与四页 ----
    (["ui/qml/MainWindow.qml", "ui/qml/qml.qrc"],                ["E1", "E6", "E7", "E8", "E9"]),
    (["ui/qml/pages/"],                                          ["E6", "E7", "E8", "E9"]),
    # ---- 提醒气泡 ----
    (["ui/qml/ReminderBubble.qml"],                              ["E16", "E18", "E19", "E20"]),
    # ---- 命令通道 / 单实例（走环境检查，不是 E 编号）----
    (["platform/SingleInstanceGuard"],                           ["SINGLE"]),
    # ---- 设置持久化 ----
    (["core/SettingsStore"],                                     ["E15"]),
    # ---- 待办（含解析层）----
    (["features/todo/"],                                         ["E10", "E11", "E12", "E13", "E14",
                                                                  "E15", "E18", "E19", "E20"]),
    # ---- 对话：本页无独立 E 断言，靠页面切换那四条兜住"页面能不能加载" ----
    (["features/conversation/", "integration/OpenAiLlmClient",
      "integration/ILlmClient"],                                  ["E7", "E8"]),
    # ---- 集成层骨架 ----
    (["integration/Scheduler", "integration/MockConnector",
      "integration/Feishu"],                                      ["E17"]),
    # ---- 凭据 ----
    (["integration/WindowsCredentialStore"],                      ["E17"]),
    # ---- 架构/扩展装配（断言就住在 main.cpp 里）----
    (["core/ExtensionManager", "core/AppCore", "app/main.cpp"],   ["E1", "E4", "E5", "E17"]),
]

# 无论改了什么都必须过的"地基"：构建本身 + 退出码 + 用户数据不被污染
ALWAYS = ["BUILD", "EXITCODE", "NOCTRL"]

# 当前 --selftest 的断言总数（app/main.cpp）。改断言数只需改这里。
# 与 selftest.ps1 / TESTING.md / DELIVERY.md 引用的上界必须一致——
# check-doc-sync.py 会核对文档侧；这个常量是脚本侧的唯一事实源。
ASSERT_MAX = 20

# 文档类改动：只跑文档同步检查，不跑任何行为断言
DOC_ONLY = [".md", ".html", ".txt"]

# 非产品代码：改了它们不影响 exe 行为，不应触发"未命中规则 → 保守跑全套"
NOT_PRODUCT = ["tools/", "docs/", "installer/", ".gitignore", "CMakeLists.txt"]


def _git_paths(args):
    """跑 git 取路径列表。

    ⚠ git 默认会把含非 ASCII 的路径**转义成八进制并加双引号**，例如
      "docs/handoff/\\344\\272\\244\\344\\273\\230.md"
    直接拿去比对后缀/前缀必然失败（曾导致纯文档改动被误判成"改了产品代码"，白跑全套）。
    必须加 -z 用 NUL 分隔、并关闭转义（-c core.quotepath=false）。
    """
    cmd = ["git", "-c", "core.quotepath=false"] + args
    r = subprocess.run(cmd, cwd=ROOT, capture_output=True)
    out = r.stdout.decode("utf-8", errors="replace")
    return [p.replace("\\", "/") for p in out.split("\0") if p.strip()]


def changed_files():
    """相对 HEAD / main 的改动文件 + 未跟踪文件。返回集合"""
    files = set()
    try:
        files.update(_git_paths(["diff", "--name-only", "-z", "HEAD"]))
        files.update(_git_paths(["ls-files", "--others", "--exclude-standard", "-z"]))
        # 与 main 分支的差异（feature 分支场景）
        files.update(_git_paths(["diff", "--name-only", "-z", "main...HEAD"]))
    except Exception as e:
        print("WARN: git 读取失败：%s" % e)
    return files


def plan(files):
    """返回 (断言集合, 是否纯文档改动)"""
    hits = set()
    touched_code = False
    for f in files:
        matched = False
        for keys, asserts in RULES:
            if any(k in f for k in keys):
                hits.update(asserts)
                matched = True
        if matched:
            touched_code = True
        elif any(f.endswith(d) for d in DOC_ONLY):
            continue                      # 文档：不影响行为
        elif any(f.startswith(p) for p in NOT_PRODUCT):
            continue                      # 工具/安装脚本：不影响 exe 行为
        else:
            # 未命中规则的**产品代码**（比如新增模块）→ 保守起见跑完整集。
            # 这是"宁可多测"的兜底：漏测的代价远大于多花 14 秒。
            touched_code = True
            hits.add("FULL")
    if not touched_code:
        return set(ALWAYS), True
    if "FULL" in hits:
    # 上界必须是**当前断言总数（ASSERT_MAX=20）**，不是 17。
    # T-292 发现：这里原来写死 range(1, 18)，而 E18~E20 正是"提醒真链路"
    #（到点弹提醒 / 指向正确 id / 完成后收起）——删宠物时最容易断的三条。
    # 新增的未命中规则模块走的正是这条兜底，却恰好漏掉它们。
        return set(ALWAYS) | {"E%d" % i for i in range(1, ASSERT_MAX + 1)}, False
    return set(ALWAYS) | hits, False


def main():
    files = changed_files()
    if not files:
        print("工作区干净（与 HEAD/main 无差异）→ 没必要跑任何东西")
        return 0

    hits, doc_only = plan(files)

    print("改动的文件（%d）：" % len(files))
    for f in sorted(files):
        print("  · %s" % f)
    print("")

    if doc_only:
        print("判定：纯文档改动 → 只需文档同步检查，不跑行为断言")
        print("命令： python tools/dev/check-doc-sync.py . && python tools/dev/gen-html-docs.py --check")
        return 0

    # 注意：EXITCODE 也以 E 开头，不能用 startswith("E") 判断
    es = sorted([h for h in hits if re.fullmatch(r"E\d+", h)],
                key=lambda x: int(x[1:]))
    other = sorted([h for h in hits if not re.fullmatch(r"E\d+", h)])

    print("判定：需要验证的范围")
    print("  行为断言：%s" % (", ".join(es) if es else "无（本次未触及行为）"))
    # A-ANIM（逐帧 sprite 连拍比对）已随宠物形态删除（T-288），
    # --snapshot 参数也不存在了。此处不再提示，否则会让人去找一个已删的开关。
    print("  地基检查：%s" % ", ".join(other))
    print("")

    if es:
        print("L1 快速验证（约 15~20s）：")
        print("  .\\tools\\dev\\selftest.ps1 -Quick -Only %s" % ",".join(es))
    else:
        print("L1 快速验证：本次无需跑行为断言")
    print("")
    print("提交前 / 每天一次（完整模式）：")
    print("  .\\tools\\dev\\selftest.ps1")
    return 0


if __name__ == "__main__":
    sys.exit(main())
