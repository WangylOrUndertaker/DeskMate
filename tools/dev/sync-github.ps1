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
    if (Test-Path "build-ninja\bin\DeskMate.exe") {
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
    if (Test-Path "build-ninja\bin\DeskMate.exe") {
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
    if (Test-Path "build-ninja\bin\DeskMate.exe") {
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
    # 门禁段结束时归零 `$LASTEXITCODE`。
    # 上面每条门禁都是 `python ... | Out-Null`，而 `$LASTEXITCODE` 是**全局**变量，
    # 它会留着"最后一个被调用的外部程序"的退出码。门禁全绿不等于那个值是 0——
    # 只要有一条门禁自身返回了非零、却被脚本判定为"可忽略"，它就会一路留到末尾。
    # **名字叫"最后退出码"，指的是最后一个外部程序，不是本脚本的成败。**
    # 显式归零，别让"别的程序的结果"冒充"本脚本的结果"。
    $global:LASTEXITCODE = 0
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

# 令牌文件候选路径：新名优先，回退旧名（T-287 改名迁移）。
# 旧名是用户本机**_已存在**的文件（改名不能动用用户的数据文件——
# 直接改路径等于让脚本找不到令牌，推送当场失败），所以这里做双查而不是硬切。
$tokenCandidates = @(
    (Join-Path $env:USERPROFILE '.workbuddy\deskmate-gh-token'),
    (Join-Path $env:USERPROFILE '.workbuddy\spiritpet-gh-token')
)
$tokenFile = $tokenCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $tokenFile) {
    throw "未找到令牌文件。请把 GitHub 令牌（repo 权限）写入以下任一文件后重试：`n  $($tokenCandidates -join "`n  ")"
}
$token = (Get-Content $tokenFile -Raw).Trim()
if (-not $token) { throw "令牌文件为空：$tokenFile" }

$env:GH_TOKEN = $token
python (Join-Path $PSScriptRoot 'github_sync.py') . -b main -m $Message
if ($LASTEXITCODE -ne 0) { throw "同步失败（退出码 $LASTEXITCODE）" }

# ── T-272：为什么"输出全绿、任务却标 failed"（2026-12-14 排查结论）──────────
#
# 先说结论：**这是本机环境对"后台任务启动过 GUI 子系统进程"的判定，不是脚本缺陷。**
# 脚本本身是好的；`exit 0` 也确实被执行了。**没有任何脚本改动能让它在带门禁时变成
# completed**——唯一能让它 completed 的办法是不启动 `DeskMate.exe`，而那正是门禁要做的事。
#
# 证据链（每条都是可复现的对照实验，不是推测）：
#   ① 后台 `exit 0` → completed；后台 `exit 1` → failed。
#      → "failed" 确实由退出码决定，不是纯外壳误标。
#   ② 本脚本末尾本来就有 `exit 0`（T-262 加的），带门禁时仍 failed。
#   ③ 逐项排除，单独测都正常：参数含空格/中文/括弧（加不加引号 argv 相同）、
#      `-Message` param 路径、`python … | Out-Null` 管道形态、后台无 TTY、
#      把 `$LASTEXITCODE` 归零、用 Start-Job 隔离 runspace。
#   ④ **A/B 单变量对照（决定性）**：两个探针脚本其余完全相同（都 `exit 0`、
#      都不改 `$LASTEXITCODE`、都后台跑）——
#        A 组启动一次 `DeskMate.exe` → **failed**
#        B 组不启动任何 exe       → **completed**
#      A 组的标准输出完整打印了"=== exit 0 ==="，即 `exit 0` 确实执行了。
#
# 所以根因是：**调用侧对"进程树里出现过 GUI 子系统进程"的任务判 failed**，
# 与脚本退出码无关。这同时解释了自测那次"STEP1~5 + E1~E23 全 PASS 却被标 failed"
# （`selftest.ps1` 同样启动 DeskMate.exe）——**同一个根因，不是两个 bug**。
#
# 已经排除的错误假设（写下来，免得下次重走）：
#   ✗ `$LASTEXITCODE` 残留门禁退出码 → 门禁段末尾归零后仍 failed；
#   ✗ 消息里的中文/括弧被拆参数 → 纯 ASCII 消息同样 failed；
#   ✗ `Start-Job` 隔离就能救 → 同样 failed（GUI 仍跑在同一桌面）。
#
# 因此本脚本**不试图"修好"这个 failed 标记**——它修不了，且改代码去迎合一个
# 环境判定只会掩盖真实问题。唯一可靠的验收判据是查 GitHub API（D-35）：
#   ✅ 任务标失败 ≠ 推送失败；以远端 main 的 SHA 为准。
#
# 保留的两处改动（都是"让语义显式"的无害改进，不是"修复"）：
#   1. 门禁段结束时归零 `$LASTEXITCODE`——名字叫"最后退出码"，它指**最后一个外部
#      程序**的结果，不是本脚本的成败，别让它冒充。
#   2. `exit 0` 保留：成功不该是"没有报错"的副产品（T-262）。
#
# 下面这行 diag 落盘用来确认"脚本确实走到了末尾"。带门禁时它会落盘、任务仍 failed，
# 这恰好第二次证明根因在调用侧。**下次再遇到"全绿却 failed"，先看这个文件在不在。**
$diag = Join-Path $PSScriptRoot "..\..\build-ninja\sync-exit.diag"
$diagMsg = "reached-exit0  $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')  Message.len=$($Message.Length) SkipGate=$SkipGate  LASTEXITCODE=$LASTEXITCODE"
try { Set-Content -Path $diag -Value $diagMsg -Encoding utf8 -ErrorAction SilentlyContinue } catch { }
Write-Host "  [diag] $diagMsg"
Write-Host "  [提示] 若本任务被标 failed 而上面已打印「已同步到 main」，属本机环境对"
Write-Host "         GUI 子进程任务的判定（T-272，见脚本尾部注释），请以 GitHub API 为准。"

$global:LASTEXITCODE = 0
exit 0
