# 一键同步代码到 GitHub（铁律 7 的执行点 —— 但**只在用户明确要求推送时才跑**，D-38）
# 为什么不再每次任务都推：一轮任务常有多次修订，"提交→改→再提交"反复全量上传要 4~5 分钟/次，
# 时间全花在上传上。本地 git commit 已经留痕，推远端按需进行。
# 用法：.\tools\dev\sync-github.ps1 -Message "feat(T-210): xxx"
#       .\tools\dev\sync-github.ps1                      # 使用默认提交信息
#       .\tools\dev\sync-github.ps1 -SkipGate             # 仅限"门禁本身刚被修好"等自举场景
# 令牌从 %USERPROFILE%\.workbuddy\spiritpet-gh-token 读取（仓库之外，不会入库）。
# 本机 git push 被网络策略阻断，只能走 GitHub Git Data API（github_sync.py）。
#
# ── 为什么同步前必须跑门禁（D-20 教训）──
# 本项目日常不走 `git commit`，而是用 Git Data API 直传远端。而 pre-commit 钩子只在
# `git commit` 时触发——于是 commit 门禁（分层依赖 / 关联文档同步 / HTML 一致性 /
# 铁律 18 自身）对**真实提交路径从未生效过**。D-20 那轮就是这样把一堆未同步的文档
# 直接推上去的。所以这里在同步前强制跑同一套检查，不通过则拒绝上传。
# T-261：`[CmdletBinding()]` 让**未声明的参数直接报错**。
# 原先没有它，`.\sync-github.ps1 -DryRun`（我自己诊断时手误写的）**不报错、静默忽略**，
# 然后照常执行完整流程——差一点就对着远端推了一次不该推的。
# 判据（与 D-46/D-47 同源）：**"我以为它没做"和"它真的没做"是两件事**。
#
# ⚠ 位置有讲究：`[CmdletBinding()]` 必须在 `param(...)` **之前**。
#   我第一次写在了 param 块之后，PowerShell 静默忽略它（不报错、不生效），
#   于是 `-DryRun` 照样被接受。**验证时看到"门禁跑完了"就以为生效了，
#   实际生效的证据应该是"未知参数被拒绝"**。
[CmdletBinding()]
param(
    [string]$Message = "chore: 同步工作区最新状态",
    # T-259：-SkipGate 必须带理由（-SkipGateReason "..."），否则拒绝执行。
    # 用户 2026-12-13："不需要给我们开发中太多自定义的空间"。
    # 一个可以静默按下的开关等于没有门禁——按下它的成本是零，事后也查不到谁按的、为什么。
    [switch]$SkipGate,
    [string]$SkipGateReason = ""
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root

# ── 同步前门禁（与 tools/dev/hooks/pre-commit 保持同一套检查）──
if (-not $SkipGate) {
    Write-Host "── 同步前门禁 ──────────────────────────────────"
    $gateFailed = @()

    # [1] 分层依赖规则（ARCHITECTURE.md 单向依赖）
    python tools/dev/check-deps.py 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "  ❌ 分层依赖违规（python tools/dev/check-deps.py 查看详情）"
        $gateFailed += "分层依赖"
    } else {
        Write-Host "  ✅ 分层依赖"
    }

    # [1b] 代码不变量（铁律 4/5/6，2026-12-14）。与 pre-commit 同一判据——
    #      两条提交路径（git commit / Git Data API 直传）必须查同一套规则，
    #      否则 D-20 那类"绕过门禁的暗道"会重新出现。
    python tools/dev/check-invariants.py . 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "  ❌ 违反代码不变量（铁律 4/5/6，python tools/dev/check-invariants.py 查看详情）"
        $gateFailed += "代码不变量"
    } else {
        Write-Host "  ✅ 代码不变量（注册表 HKCU / 无空 catch / QML 零逻辑）"
    }

    # [2] 关联文档同步（铁律 17）+ [5] 任务可追溯性（铁律 8）
    python tools/dev/check-doc-sync.py 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "  ❌ 关联文档失同步 / 任务不可追溯（python tools/dev/check-doc-sync.py 查看详情）"
        $gateFailed += "文档同步"
    } else {
        Write-Host "  ✅ 关联文档同步 + 任务可追溯"
    }

    # [2b] UI 设计规范 R1~R8（D-44 / T-256）
    # D-20 教训：门禁必须同时接入 git commit 钩子与 GitHub 同步脚本，
    # 否则日常走同步脚本时这条规则从未生效过。
    python tools/dev/check-ui-spec.py 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "  ❌ UI 设计规范违规（python tools/dev/check-ui-spec.py 查看详情）"
        $gateFailed += "UI 规范"
    } else {
        Write-Host "  ✅ UI 设计规范 R1~R8"
    }

    # [2c] 脚本可解析 + 可发现 + 拒绝未知参数（T-260 / T-265）
    # 这一项对本脚本自己尤其重要：它只在"用户说推 GitHub"时才被执行，
    # 一旦它自己语法坏了，症状是"推送直接失败"，而提交门禁全绿。
    python tools/dev/check-scripts.py --quiet 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "  ❌ 脚本检查未通过（语法/摘要/参数守卫，python tools/dev/check-scripts.py 查看详情）"
        $gateFailed += "脚本检查"
    } else {
        Write-Host "  ✅ 脚本可解析 + 可发现 + 拒绝未知参数"
    }

    # [4] 用户可见 HTML 文档与数据源一致（D-16）
    python tools/dev/gen-html-docs.py --check 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "  ❌ HTML 文档过期（python tools/dev/gen-html-docs.py 重新生成）"
        $gateFailed += "HTML 文档"
    } else {
        Write-Host "  ✅ HTML 文档最新"
    }

    # [5] 不弹控制台（T-217）：CMakeLists 的 WIN32_EXECUTABLE 若被误删，
    # exe 会退回 CONSOLE 子系统，用户双击就见到黑窗。
    if (Test-Path "build-ninja\bin\SpiritPet.exe") {
        python tools/dev/check-no-console.py 2>&1 | Out-Null
        if ($LASTEXITCODE -ne 0) {
            Write-Host "  ❌ 控制台窗口检测失败（python tools/dev/check-no-console.py 查看详情）"
            $gateFailed += "无控制台"
        } else {
            Write-Host "  ✅ 无控制台窗口（GUI 子系统）"
        }
    } else {
        Write-Host "  ⏭  跳过控制台检查（exe 未构建）"
    }

    # [6] 自测不污染用户数据（T-219）：强杀后必须能在下次启动还原用户设置
    if (Test-Path "build-ninja\bin\SpiritPet.exe") {
        python tools/dev/check-selftest-restore.py 2>&1 | Out-Null
        if ($LASTEXITCODE -ne 0) {
            Write-Host "  ❌ 自测兜底还原失效（python tools/dev/check-selftest-restore.py 查看详情）"
            $gateFailed += "兜底还原"
        } else {
            Write-Host "  ✅ 自测不污染用户数据"
        }
    }

    # [7] 单实例有效（T-220）：Windows 上 removeServer() 是空实现 + 管道允许多实例，
    # 旧逻辑导致第二个实例也能启动。坏了的症状极隐蔽（自测偶发 E9 fired=0）。
    if (Test-Path "build-ninja\bin\SpiritPet.exe") {
        python tools/dev/check-single-instance.py 2>&1 | Out-Null
        if ($LASTEXITCODE -ne 0) {
            Write-Host "  ❌ 单实例机制失效（python tools/dev/check-single-instance.py 查看详情）"
            $gateFailed += "单实例"
        } else {
            Write-Host "  ✅ 单实例有效（第二实例自行退出）"
        }
    }

    if ($gateFailed.Count -gt 0) {
        Write-Host ""
        Write-Host "同步被拒绝：$($gateFailed -join '、') 未通过。"
        Write-Host "修复后重试。确属自举场景（如门禁脚本本身刚修好）才可用 -SkipGate。"
        exit 1
    }
    Write-Host "──────────────────────────────────────────────"
} else {
    # T-259：豁免必须留痕。空理由直接拒绝，不接受"我先跳过之后再说"。
    if ([string]::IsNullOrWhiteSpace($SkipGateReason) -or $SkipGateReason.Length -lt 6) {
        # 注意：PowerShell 双引号字符串**不能用反斜杠转义**——`\"` 会把字符串提前结束，
        # 后面那个 `<` 就暴露成重定向操作符，整个脚本变成 ParseException（本轮踩过，
        # 症状是 "The '<' operator is reserved"，而且只有走到这个分支才报）。
        # 正确写法是反引号转义，或者干脆不用引号字符。
        Write-Host '❌ -SkipGate 必须同时给出 -SkipGateReason "至少 6 字的原因"。' -ForegroundColor Red
        Write-Host "   理由会打进日志，作为事后审计依据。"
        Write-Host "   用户 2026-12-13：「不需要给我们开发中太多自定义的空间」——"
        Write-Host "   可以静默按下的开关等于没有门禁。"
        exit 1
    }
    Write-Warning "已跳过同步前门禁（-SkipGate）。理由：$SkipGateReason"
    Write-Host "   本次跳过已记录：$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')  $SkipGateReason" `
        -ForegroundColor DarkYellow
}

$tokenFile = Join-Path $env:USERPROFILE '.workbuddy\spiritpet-gh-token'
if (-not (Test-Path $tokenFile)) {
    throw "未找到令牌文件：$tokenFile。请把 GitHub 令牌（repo 权限）写入该文件后重试。"
}
$token = (Get-Content $tokenFile -Raw).Trim()
if (-not $token) { throw "令牌文件为空：$tokenFile" }

$env:GH_TOKEN = $token
python (Join-Path $PSScriptRoot 'github_sync.py') . -b main -m $Message
if ($LASTEXITCODE -ne 0) { throw "同步失败（退出码 $LASTEXITCODE）" }

# T-262：显式声明"成功"。
#
# 为什么需要这一行（2026-12-13 实测）：
#   本脚本原先以 `if (...) { throw }` 结尾——失败路径写得很明确，成功路径却是
#   **隐式**的（靠 PowerShell 自己的退出码语义）。实测结果是：脚本真实退出码为 0、
#   GitHub 上也确实出现了新提交，但调用方（自动化任务）仍把整次执行标成 failed。
#   三次推送、三次都这样。
#
# 判据：**"成功"不该是"没有报错"的副产品，而该被显式说出来。**
#   只写失败分支的脚本，等于让调用方去猜成功长什么样。
#
# 说明（保留事实，不夸大）：我未能证明这一行就是那三次 failed 的根因——
#   实测脚本退出码本来就是 0，问题更可能在调用侧的判定方式。
#   但显式 exit 0 是无害的，且消除"成功靠推断"这个歧义。
#   **远端是否真的收到了，唯一可靠判据是查 GitHub API，而不是看本地输出**（D-35）。
exit 0
