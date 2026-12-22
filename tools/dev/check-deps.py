#!/usr/bin/env python3
"""分层依赖规则检查：验证代码遵守 ARCHITECTURE.md 的单向依赖规则。

规则（上层 -> 下层，禁止反向）：
    app      -> 任意层
    features -> core / platform / interfaces / integration
    core     -> interfaces / platform（禁止 features / integration）
    platform -> interfaces（禁止 core / features / integration）
    integration -> interfaces（禁止 core / platform / features / app）
    interfaces -> 无（禁止任何实现层）

**组合根例外（T-926 / 清单第 1、2 条）**：
    `core/AppCore.cpp` 是事实上的组合根——它 new 出各 features 并 include 其头文件。
    历史文档写"组合根在 app/main.cpp"，与代码不符；代码注释自己写明了
    "为什么在这里 new 而不是在 app/main.cpp"。与其让规则和代码永远对不上，
    不如把这条例外**显式登记**在这里：只有 `core/AppCore.cpp` 一个文件除外，
    其它 core 文件仍受 core 层规则约束。

用法：python tools/dev/check-deps.py [项目根目录]
退出码：0 = 通过；1 = 有违规。
"""
import os
import re
import sys

# 同目录工具：未知参数直接报错，不再静默当路径用（T-266 / D-48）
import _cliargs

LAYERS = ["app", "core", "platform", "interfaces", "integration", "features"]
ALLOWED = {
    "app": set(LAYERS),
    "features": {"core", "platform", "interfaces", "integration"},
    "core": {"interfaces", "platform"},
    "platform": {"interfaces"},
    "integration": {"interfaces"},
    "interfaces": set(),
}

# 组合根例外：文件路径（相对项目根，正斜杠） -> 该文件实际允许的额外目标层
# 只登记**已存在的既成事实**，不预留"以后可能需要"的口子。
COMPOSITION_ROOT = {
    "core/AppCore.cpp": {"features", "integration"},
    # T-937：命令通道是组合根的命***臂（AppCore 友元，按命令分发到具体扩展），
    # 与 AppCore 同属「知道有哪些扩展」的组合根表面，显式登记例外，不外溢到整个 core。
    "core/CommandChannel.cpp": {"features", "integration"},
}

INCLUDE_RE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.M)


def layer_of(path, root):
    """从路径判层。

    T-926 修复的缺陷：原实现是
        return rel.split("/", 1)[0] if "/" in rel else ""
    对**直接位于层根目录下的文件**（rel 里不含 "/"，如 "core/AppCore.cpp" 相对
    core/ 时是 "AppCore.cpp"）返回空串 → 调用方 `continue` 跳过 →
    core/AppCore.cpp 从未被检查过。而它恰恰是对外依赖最多的文件
    （7 处 features/ + 2 处 integration/）。门禁"全绿"是因为它根本没看这个文件。

    正确做法：取相对路径的**第一段**，无论后面还有没有子目录。
    注意 os.walk 传进来的 dirpath 是目录，用它判层即可；
    文件名不参与判层（同目录下的文件继承所在层）。
    """
    rel = os.path.relpath(path, root).replace("\\", "/")
    if rel in (".", ""):
        return ""
    head = rel.split("/", 1)[0]
    return head if head in LAYERS else ""


def target_layer(inc, root):
    # 形如 "core/PetEngine.h" 或 "platform/xxx.h" 的路径式 include
    head = inc.split("/", 1)[0]
    if head in LAYERS and "/" in inc:
        return head
    # 与自身同目录的相对 include（"PetEngine.h"）不跨层，忽略
    return None


def main():
    bad = _cliargs.reject_unknown(sys.argv, script_name="check-deps.py")
    if bad:
        return bad
    root = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else ".")
    violations = []
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = [d for d in dirnames if not d.startswith("build") and d not in (".git", "ui", "tools", "docs")]
        layer = layer_of(dirpath, root)
        if layer not in LAYERS:
            continue
        for fn in filenames:
            if not fn.endswith((".h", ".cpp")):
                continue
            path = os.path.join(dirpath, fn)
            rel = os.path.relpath(path, root).replace("\\", "/")
            allowed = ALLOWED[layer]
            # 组合根例外只对登记过的具体文件生效，不外溢到整层
            extra = COMPOSITION_ROOT.get(rel, set())
            try:
                text = open(path, encoding="utf-8", errors="ignore").read()
            except OSError:
                continue
            for inc in INCLUDE_RE.findall(text):
                tgt = target_layer(inc, root)
                if tgt and tgt != layer and tgt not in allowed and tgt not in extra:
                    note = ""
                    if extra:
                        note = f"  (组合根已允许 {sorted(extra)})"
                    violations.append(f"{rel} -> {inc}{note}")
                # T-1012：features 同层跨模块 include 也拦（一功能一目录、可整体删除 R5）。
                # 共享纯函数应下沉 integration/interfaces，不得 features/A 直接 include features/B。
                if layer == "features" and inc.startswith("features/"):
                    src_mod = rel.split("/")[1] if rel.count("/") >= 2 else ""
                    inc_mod = inc.split("/")[1] if inc.count("/") >= 2 else ""
                    if src_mod and inc_mod and src_mod != inc_mod:
                        violations.append(f"{rel} -> {inc}（features 跨模块，共享代码应下沉 integration/interfaces）")

    if violations:
        print(f"❌ 分层依赖违规 {len(violations)} 处：")
        for v in violations:
            print("  ", v)
        sys.exit(1)
    exercised = ", ".join(sorted(COMPOSITION_ROOT))
    print(f"✅ 分层依赖检查通过：所有 include 遵守单向依赖规则"
          f"（组合根例外已登记：{exercised}）")


if __name__ == "__main__":
    main()
