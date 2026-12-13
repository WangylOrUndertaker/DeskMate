#!/usr/bin/env python3
"""分层依赖规则检查：验证代码遵守 ARCHITECTURE.md 的单向依赖规则。

规则（上层 -> 下层，禁止反向）：
    app      -> 任意层
    features -> core / platform / interfaces / integration
    core     -> interfaces / platform（禁止 features / integration）
    platform -> interfaces（禁止 core / features / integration）
    integration -> interfaces（禁止 core / platform / features / app）
    interfaces -> 无（禁止任何实现层）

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
INCLUDE_RE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.M)


def layer_of(path, root):
    rel = os.path.relpath(path, root).replace("\\", "/")
    return rel.split("/", 1)[0] if "/" in rel else ""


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
            try:
                text = open(path, encoding="utf-8", errors="ignore").read()
            except OSError:
                continue
            for inc in INCLUDE_RE.findall(text):
                tgt = target_layer(inc, root)
                if tgt and tgt != layer and tgt not in ALLOWED[layer]:
                    violations.append(f"{os.path.relpath(path, root)} -> {inc}")

    if violations:
        print(f"❌ 分层依赖违规 {len(violations)} 处：")
        for v in violations:
            print("  ", v)
        sys.exit(1)
    print("✅ 分层依赖检查通过：所有 include 遵守单向依赖规则")


if __name__ == "__main__":
    main()
