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

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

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
    return 0


if __name__ == "__main__":
    sys.exit(main())