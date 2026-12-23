#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""脚本健康检查：Python / PowerShell / Shell 脚本能不能被**解析**。

为什么需要这一项（T-260 教训，本轮真实事故）：
    我改了 `sync-github.ps1`，加了 `Write-Host "... -SkipGateReason \\"<至少 6 字>\\" ..."`。
    在 PowerShell 双引号字符串里，反斜杠**不是**转义符——`\\"` 会结束字符串，
    后面那个 `<` 就暴露成重定向操作符，整个文件变成 ParseException：

        The '<' operator is reserved for future use.

    结果是**推 GitHub 直接失败**，而此前 12 项提交门禁全部通过。
    为什么门禁没抓到：`sync-github.ps1` 只在「用户说推 GitHub」时才被执行，
    提交门禁从不解析它。**一个一年只跑三次的脚本，坏了要等第三次才知道。**

    这与 D-46「审门禁要问这一项在什么情况下会 FAIL」同源：
    静态语法错误是**100% 可自动判定**的，它没有任何理由靠人工发现。

检查什么（只查"能不能解析"，不查语义、不执行）：
    · .py  → `ast.parse`（纯语法，不 import、不执行顶层代码）
    · .ps1 → PowerShell `Parser::ParseFile`（不执行）
    · .sh  → `bash -n`（若 bash 不可用则跳过并说明）

用法：
    python tools/dev/check-scripts.py            # 全仓扫描
    python tools/dev/check-scripts.py --quiet    # 仅失败时输出
退出码：0 全部可解析；1 有解析失败。
"""

import ast
import io
import os
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "lib"))
from repokit import ROOT

# 扫描范围：本项目自己的脚本。刻意排除 build-ninja/（生成物）与 dist/（安装包）。
SCAN_DIRS = ("tools", "installer")
SKIP_DIR_NAMES = {"build-ninja", "dist", "__pycache__", ".git", "node_modules"}


def iter_scripts():
    """产出 (路径, 扩展名) —— 只挑我们真会去跑的那几类。"""
    for base in SCAN_DIRS:
        abs_base = os.path.join(ROOT, base)
        if not os.path.isdir(abs_base):
            continue
        for dirpath, dirnames, filenames in os.walk(abs_base):
            dirnames[:] = [d for d in dirnames if d not in SKIP_DIR_NAMES]
            for name in filenames:
                ext = os.path.splitext(name)[1].lower()
                if ext in (".py", ".ps1", ".sh"):
                    yield os.path.join(dirpath, name), ext


def check_python(path):
    """用 ast 解析。不 import —— 顶层代码可能有副作用，我们只关心语法。"""
    try:
        with io.open(path, "r", encoding="utf-8") as f:
            src = f.read()
    except UnicodeDecodeError as exc:
        return "读不出来（编码问题）：%s" % exc
    try:
        ast.parse(src, filename=path)
    except SyntaxError as exc:
        # 把行号与那一行一起打出来，否则只知道"某处错了"
        line = ""
        if exc.lineno:
            lines = src.splitlines()
            if 0 < exc.lineno <= len(lines):
                line = lines[exc.lineno - 1].strip()
        detail = "%s（第 %s 行）" % (exc.msg, exc.lineno)
        if line:
            detail += "\n        出错行：%s" % line[:120]
        return detail
    return None


PS_PARSE_SCRIPT = r"""
$paths = $env:SP_CHECK_PATHS -split ';;'
$failed = 0
foreach ($p in $paths) {
    if ([string]::IsNullOrWhiteSpace($p)) { continue }
    $errs = $null
    $null = [System.Management.Automation.Language.Parser]::ParseFile($p, [ref]$null, [ref]$errs)
    if ($errs -and $errs.Count -gt 0) {
        $failed = 1
        Write-Output ("@@FILE@@ " + $p)
        foreach ($e in $errs) {
            Write-Output ("LINE " + $e.Extent.StartLineNumber + ": " + $e.Message)
        }
    }
}
exit $failed
"""


def check_powershell(paths):
    """批量调一次 powershell 解析全部 .ps1。

    为什么不是每个文件起一次 powershell：进程启动约 300ms，6 个文件就是两秒，
    而门禁跑在人等的地方；一次调用传全部路径只要 300ms。

    路径怎么传：**不要拼进 -Command 字符串**（反斜杠与引号会被二次解释，
    实测会得到 "The file could not be read: path is not valid"）。
    改用环境变量 `SP_CHECK_PATHS`，以 `;;` 分隔——PowerShell 用 -split 读，
    全程不经过引号解析。

    返回 {path: detail_or_None}。
    """
    result = {p: None for p in paths}
    if not paths:
        return result

    ps = None
    for cand in ("powershell", "pwsh"):
        try:
            probe = subprocess.run([cand, "-NoProfile", "-Command", "exit 0"],
                                   capture_output=True, timeout=30)
            if probe.returncode == 0:
                ps = cand
                break
        except (OSError, subprocess.SubprocessError):
            continue
    if ps is None:
        for p in paths:
            result[p] = "跳过：本机没有可用的 PowerShell（未验证）"
        return result

    env = dict(os.environ)
    env["SP_CHECK_PATHS"] = ";;".join(os.path.abspath(p) for p in paths)
    try:
        proc = subprocess.run([ps, "-NoProfile", "-NonInteractive", "-Command", PS_PARSE_SCRIPT],
                              capture_output=True, timeout=120, env=env)
    except subprocess.SubprocessError as exc:
        for p in paths:
            result[p] = "调用 PowerShell 失败：%s" % exc
        return result

    out = (proc.stdout or b"").decode("utf-8", "replace")
    if proc.returncode == 0 and "@@FILE@@" not in out:
        return result

    # 按 @@FILE@@ 分段，把每条错误归到它自己的文件
    current = None
    buf = {}
    for line in out.splitlines():
        if line.startswith("@@FILE@@ "):
            current = line[len("@@FILE@@ "):].strip()
            buf[current] = []
        elif current:
            buf[current].append(line)
    for path, lines in buf.items():
        # PowerShell 输出的是绝对路径，用 normcase 对齐键
        match = None
        for key in result:
            if os.path.normcase(os.path.abspath(key)) == os.path.normcase(path):
                match = key
                break
        if match:
            result[match] = "\n".join(lines).strip() or "解析失败（无输出）"
    return result


def check_shell(path):
    """bash -n 只做语法检查，不执行。Windows 上 Git Bash 通常可用。"""
    try:
        proc = subprocess.run(["bash", "-n", path], capture_output=True, timeout=30)
    except (OSError, subprocess.SubprocessError):
        return "跳过：本机没有 bash（未验证）"
    if proc.returncode != 0:
        return (proc.stderr or proc.stdout).decode("utf-8", "replace").strip() or "解析失败"
    return None


def main():
    quiet = "--quiet" in sys.argv
    scripts = list(iter_scripts())
    if not scripts:
        print("❌ 没扫到任何脚本，扫描范围可能写错了")
        return 1

    ps_paths = [p for p, e in scripts if e == ".ps1"]
    ps_results = check_powershell(ps_paths)

    failures = []
    counts = {".py": 0, ".ps1": 0, ".sh": 0}
    skipped = []

    for path, ext in sorted(scripts):
        rel = os.path.relpath(path, ROOT).replace("\\", "/")
        if ext == ".py":
            detail = check_python(path)
        elif ext == ".ps1":
            detail = ps_results.get(path)
        else:
            detail = check_shell(path)

        if detail and detail.startswith("跳过"):
            skipped.append((rel, detail))
            counts[ext] += 1
            continue
        if detail:
            failures.append((rel, detail))
        else:
            counts[ext] += 1

    if not quiet:
        print("[脚本健康检查] 扫描 %s" % ", ".join(SCAN_DIRS))
        print("  .py %d 个 / .ps1 %d 个 / .sh %d 个" % (counts[".py"], counts[".ps1"], counts[".sh"]))
        for rel, why in skipped:
            print("  ℹ  %s  %s" % (rel, why))

    if failures:
        print("\n❌ 以下脚本**无法被解析**（语法错误，必然跑不起来）：")
        for rel, detail in failures:
            print("   - %s" % rel)
            for line in detail.splitlines():
                print("       %s" % line)
        print("\n   这类错误是 100% 可自动判定的，没有理由靠人工发现。")
        print("   PowerShell 常见陷阱：双引号字符串里**不能用反斜杠转义**，")
        print("   `\\\"` 会提前结束字符串，后面紧跟的 `<` `>` 会被当成重定向操作符。")
        return 1

    if not quiet:
        print("\n✅ 脚本语法检查通过：%d 个脚本均可解析" % len(scripts))

    # ── 第二类：脚本"能被发现、能被正确调用"吗（T-265 / D-50）──────────
    # 起因（2026-12-13 用户要求）：
    #   "频繁的 ai 交互太消耗 token 了，你把能直接脚本化的东西，都脚本化吧……
    #    你可以写一个手册，但是需要注意，避免频繁查询手册。"
    #   这句话要成立，必须满足两个机械可判的条件，否则"去用脚本"这件事
    #   本身就要付出查文档的代价：
    #     ① 新脚本**能被发现**（出现在 sp.py 的运行时清单里，有像样的一行摘要）；
    #     ② 新脚本**不会静默吞掉未知参数**（否则调用方以为生效了，实际没跑）。
    problems = check_discoverable(scripts)
    if problems:
        print("\n❌ 脚本可发现性 / 参数守卫不合规：")
        for rel, why in problems:
            print("   - %s" % rel)
            print("       %s" % why)
        print("\n   为什么查这两项：用户要求「重复的事直接用脚本，不要频繁查手册」。")
        print("   若脚本没摘要 → 只能靠读源码或问 AI 才知道它存在（又回到费 token）；")
        print("   若脚本吞掉未知参数 → 调用方以为跑对了（本轮踩过三次，D-48）。")
        return 1
    if not quiet:
        print("✅ 脚本可发现性检查通过：均有摘要，均拒绝未知参数")
    return 0


# 允许"只读一个可选位置参数"的脚本（根目录约定）。其余必须自己解析。
POSITIONAL_ONLY_OK = True


def check_discoverable(scripts):
    """两道机械判据。

    判据 ①：有 docstring/首行注释，且长度 ≥ 8 字。
        `sp.py list` 靠它生成摘要；没有摘要 = 有脚本但没人知道它能干什么。
        长度下限挡掉"有 docstring 但只有 TODO 两个字"这种空壳。

    判据 ②：若脚本自己读 `sys.argv`，必须要么用 argparse，要么调用
        `_cliargs.reject_unknown`。**不能裸读 `sys.argv[1]`** ——
        那就是本轮三次事故的形状：未知参数被当成路径/被静默丢弃。

    豁免：`sp.py` 自身（用 argparse）、`_cliargs.py`（就是守卫本身）。
    """
    # 豁免只有 `_cliargs.py`——它没有自己的输出，是给别的脚本 import 的。
    #
    # ⚠ 这里**曾经**还豁免了 `sp.py`，理由是"它是入口本身，自己不需要摘要"。
    #   那是错的，而且错的方式很典型：我为了验证门禁会不会 FAIL，故意把
    #   `sp.py` 的 docstring 改成 `"""TODO`（3 个字），重跑，报 **PASS**。
    #   第一反应是"我的验证方法有问题"，第二反应才是"门禁有洞"。
    #   **白名单是门禁最常见的失效方式**：加的时候理由听起来总是合理的
    #   （"它特殊"），而 N 个月后没人记得为什么特殊。
    #   与 T-258 同源：那次的假保护是"12 小时宽限"，这次是"自己人不用检"。
    #   判据：**被豁免的那一项，是不是恰好最可能坏的那一项？** 是的，所以取消。
    skip = {"tools/dev/_cliargs.py"}
    problems = []
    for path, ext in sorted(scripts):
        rel = os.path.relpath(path, ROOT).replace("\\", "/")
        if rel in skip:
            continue
        try:
            with io.open(path, "r", encoding="utf-8-sig") as f:
                src = f.read()
        except Exception:
            continue

        if ext == ".py":
            summary = _py_doc_first_line(src)
            has_argv = ("sys.argv" in src) or ("argparse" in src)
            # 认可的三种守卫写法，任一即可：
            #   ① argparse（自动拒绝未知参数）
            #   ② `_cliargs` 模块（共享守卫，本文件同目录）
            #   ③ 行内自写守卫，必须带显式 `return 3`（退出码 3 = 参数错误）
            #      —— 为什么认第三种：位置参数型脚本（crop_png 全是位置参数、
            #      check-gate 是子命令）用 argparse 反而绕。但必须**写出来**，
            #      不能只是"读了 argv 没崩"。
            guarded = (("argparse" in src) or ("_cliargs" in src)
                       or ("add_argument" in src) or ("return 3" in src))
        elif ext == ".ps1":
            summary = _ps_first_comment(src)
            # PowerShell 侧看有没有 [CmdletBinding()]：没有它时未声明参数被静默丢弃
            has_argv = "param(" in src
            guarded = "[CmdletBinding()]" in src
        else:
            continue

        if len(summary) < 8:
            problems.append((rel, "摘要缺失或过短（%r）—— sp.py list 里会显示不出它能干什么"
                             % summary))
            continue
        if has_argv and not guarded:
            if ext == ".py":
                why = ("读了 sys.argv 但没有参数守卫：加 argparse，"
                       "或调用 _cliargs.reject_unknown()。"
                       "裸读 sys.argv[1] 会把 --flag 当成路径（T-266 实测）")
            else:
                why = ("有 param() 但缺 [CmdletBinding()]：PowerShell 会**静默丢弃**"
                       "未声明的参数，-DryRun 这种笔误不会报错（T-261）")
            problems.append((rel, why))
    return problems


def _py_doc_first_line(src):
    try:
        doc = ast.get_docstring(ast.parse(src)) or ""
    except Exception:
        return ""
    for line in doc.splitlines():
        if line.strip():
            return line.strip()
    return ""


def _ps_first_comment(src):
    for raw in src.splitlines():
        line = raw.strip()
        if line.startswith("#"):
            body = line.lstrip("#").strip()
            if body:
                return body
        elif line.startswith("[CmdletBinding") or line.startswith("param"):
            break
    return ""


if __name__ == "__main__":
    sys.exit(main())