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
param(
    [string]$Message = "chore: 同步工作区最新状态",
    [switch]$SkipGate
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

    # [2] 关联文档同步（铁律 17）+ [5] 任务可追溯性（铁律 8）
    python tools/dev/check-doc-sync.py 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "  ❌ 关联文档失同步 / 任务不可追溯（python tools/dev/check-doc-sync.py 查看详情）"
        $gateFailed += "文档同步"
    } else {
        Write-Host "  ✅ 关联文档同步 + 任务可追溯"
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
    Write-Warning "已跳过同步前门禁（-SkipGate）。仅限自举场景使用，不得用于常规交付。"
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
