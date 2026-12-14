# -*- coding: utf-8 -*-
"""
按改动选择测试范围（测试分级，2026-12-10 用户提出）
=================================================================
用户原话：
  "我们做功能修改后，你需要进行测试，但是全套测试流程太长了，并且功能的修正和测试
   的内容可能八竿子打不到，你有什么高见……我们尽量修改了什么内容，就测什么地方，
   然后比如我们一天，可以测一次全部功能，不要每次所有功能都测一遍。"

实测数据（据此设计，不是拍脑袋）：
  完整 selftest 链路 51.9s，其中
    · --selftest 本体         14.2s  ← E1~E17 全跑
    · check-selftest-restore  23.0s  ← 强制重启两次验证兜底还原
    · check-no-console         6.2s
    · check-single-instance    5.7s
    · 构建（无改动）           3.3s
    · 三个文档/依赖检查        1.0s
  "全套"贵在三个**环境类**检查（合计 35s），而它们和"改了个按钮文字"毫无关系。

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
RULES = [
    # ---- 窗口系统能力（置顶/任务栏/穿透/状态）----
    (["core/PetEngine.cpp", "core/PetEngine.h"],                 ["E1", "E2", "E3", "E4", "E10", "E12"]),
    (["platform/SystemIntegrationWin"],                          ["E1", "E2"]),
    # ---- 命令通道 / 单实例 ----
    (["platform/SingleInstanceGuard"],                           ["E5", "E6"]),
    # ---- 设置持久化与面板 ----
    (["core/SettingsStore"],                                     ["E11", "E15", "E16"]),
    (["ui/qml/SettingsPanel.qml"],                               ["E11"]),
    (["ui/qml/PetSwitch.qml", "ui/qml/PetPrimaryButton.qml",
      "ui/qml/PetSecondaryButton.qml"],                          ["E11"]),
    # ---- 宠物形象 / 动画 ----
    (["ui/qml/PetView.qml"],                                     ["A-ANIM"]),   # 走截图像素比对，不是 E 断言
    (["ui/assets/pet/"],                                         ["A-ANIM"]),
    (["features/pet/PetModel"],                                  ["E11"]),
    (["features/pet/PetAnimationController"],                    ["E12"]),
    # ---- 通知 ----
    (["core/CapabilityBus", "platform/SystemIntegrationWin"],     ["E8"]),
    # ---- 待办 ----
    (["features/todo/"],                                         ["E9", "E24"]),
    # ---- 对话（AI 接口/流式/面板）----
    # E23 跟着对话扩展走：它验的是 renderMessageBody 的安全边界（T-254），
    # 而该方法就住在 ConversationExtension 里
    (["features/conversation/"],                                 ["E13", "E14", "E15", "E16", "E23"]),
    (["integration/OpenAiLlmClient", "integration/ILlmClient"],  ["E13", "E15", "E16"]),
    (["ui/qml/ChatPanel.qml"],                                   ["E14", "E23"]),
    # ---- 集成层骨架 ----
    (["integration/Scheduler", "integration/MockConnector"],      ["E6"]),
    # ---- 凭据 ----
    (["integration/WindowsCredentialStore"],                      ["E7"]),
    # ---- 皮肤与设置项 ----
    # T-279：平台层全屏检测器整条链路已删除，映射一并移除——
    # 留着一条指向不存在文件的映射，等于让"改了全屏逻辑该跑 E11"这条提示永远是空话。
    # 现在皮肤/设置项改动落到 SettingsStore 与 PetModel，由下面这条覆盖。
    (["core/SettingsStore", "features/pet/PetModel"],             ["E11"]),
    # ---- 架构/扩展装配 ----
    (["core/ExtensionManager", "core/PetApplication", "app/main.cpp"], ["E1", "E4", "E5"]),
]

# 无论改了什么都必须过的"地基"：构建本身 + 退出码 + 用户数据不被污染
ALWAYS = ["BUILD", "EXITCODE", "NOCTRL"]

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
        return set(ALWAYS) | {"E%d" % i for i in range(1, 18)}, False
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
    if "A-ANIM" in hits:
        print("  形象动画：需要 --snapshot 连拍比对帧推进（见 TESTING.md）")
    print("  地基检查：%s" % ", ".join(other))
    print("")

    if es:
        print("L1 快速验证（约 15~20s）：")
        print("  .\\tools\\dev\\selftest.ps1 -Quick -Only %s" % ",".join(es))
    else:
        print("L1 快速验证：本次无需跑行为断言")
    print("")
    print("提交前 / 每天一次（约 52s）：")
    print("  .\\tools\\dev\\selftest.ps1")
    return 0


if __name__ == "__main__":
    sys.exit(main())
