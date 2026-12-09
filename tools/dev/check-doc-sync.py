#!/usr/bin/env python3
"""关联文档同步检查：防止"改了一处、漏了关联处"（铁律 17）。

检查三类联动：
  1. 断言编号一致性 —— selftest.ps1 的断言范围、TESTING.md 断言表、README 当前状态、
     WORKFLOW / PROCESS-CHECKLIST 门禁，对"最后一个断言编号"的描述必须一致。
     以 TESTING.md 断言表中的最大编号为事实源。
  2. 目录树完整性 —— 项目根目录下的每个一级目录（含 docs/ 的二级目录）都必须出现在
     README 的目录结构树里。
  3. 文档地图链接有效性 —— README / PROCESS-CHECKLIST 文档地图、AI_WORK_GUIDE 阅读顺序
     中引用的相对路径必须真实存在。

用法：python tools/dev/check-doc-sync.py [项目根目录]
退出码：0 = 通过；1 = 有失同步项。
"""
import os
import re
import sys

# 这些目录是构建产物 / 版本控制内部目录，不属于"项目结构"，不要求出现在 README 目录树
IGNORED_DIRS = {".git", ".workbuddy", "build-ninja", "build-debug", "build-vs", "__pycache__"}
ASSERT_RANGE_RE = re.compile(r"foreach\s*\(\s*\$e\s+in\s+1\.\.(\d+)\s*\)")
E_RANGE_RE = re.compile(r"E1~E(\d+)")
MAX_E_IN_TESTING_RE = re.compile(r"^\|\s*E(\d+)\b", re.M)
LINK_RE = re.compile(r"\[[^\]]+\]\(([^)]+)\)")
READ_ORDER_RE = re.compile(r"^\|\s*\d+b?\s*\|\s*\[([^\]]+)\]\(([^)]+)\)", re.M)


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


def max_assertion_in_testing(text):
    """TESTING.md 断言表里的最大 E 编号 = 当前断言总数。"""
    nums = [int(m) for m in MAX_E_IN_TESTING_RE.findall(text)]
    return max(nums) if nums else 0


def check_assertion_numbers(root, errors):
    print("[1] 断言编号一致性")
    testing = os.path.join(root, "docs", "test", "TESTING.md")
    if not os.path.isfile(testing):
        fail(errors, "缺少 docs/test/TESTING.md，无法确定断言事实源")
        return
    expected = max_assertion_in_testing(read(testing))
    print(f"  事实源：TESTING.md 断言表最大编号 = E{expected}")

    checks = [
        ("tools/dev/selftest.ps1", "selftest.ps1 断言范围",
         lambda t: ASSERT_RANGE_RE.search(t)),
        ("README.md", "README 当前状态",
         lambda t: E_RANGE_RE.search(t)),
        ("docs/dev/WORKFLOW.md", "WORKFLOW 门禁",
         lambda t: E_RANGE_RE.search(t)),
        ("docs/dev/AI_WORK_GUIDE.md", "AI_WORK_GUIDE 自验表",
         lambda t: E_RANGE_RE.search(t)),
    ]
    for rel, label, finder in checks:
        path = os.path.join(root, rel)
        if not os.path.isfile(path):
            fail(errors, f"{label}：文件不存在 {rel}")
            continue
        m = finder(read(path))
        if not m:
            fail(errors, f"{label}：未找到断言范围描述（应写 E1~E{expected}）")
            continue
        got = int(m.group(1))
        if got != expected:
            fail(errors, f"{label}：写的是 1..{got} / E1~E{got}，实际应为 {expected}（TESTING.md 有 E{expected}）")
        else:
            print(f"  ✅ {label} = {got}")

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
        ("docs/dev/AI_WORK_GUIDE.md", "AI_WORK_GUIDE 阅读顺序"),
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


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    root = os.path.normpath(root)
    print(f"关联文档同步检查  项目根：{root}\n")
    errors = []
    check_assertion_numbers(root, errors)
    check_dir_tree(root, errors)
    check_doc_map_links(root, errors)
    check_hook_enabled(root, errors)
    print()
    if errors:
        print(f"❌ 发现 {len(errors)} 处文档失同步：")
        for e in errors:
            print(f"   - {e}")
        return 1
    print("✅ 关联文档同步检查通过：断言编号、目录树、文档地图链接均一致")
    return 0


if __name__ == "__main__":
    sys.exit(main())
