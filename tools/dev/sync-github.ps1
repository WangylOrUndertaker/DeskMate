# 一键同步代码到 GitHub（铁律 7 的执行点 —— 但**只在用户明确要求推送时才跑**，D-38）
# 用法：.\tools\dev\sync-github.ps1                     # 正常推送
#       .\tools\dev\sync-github.ps1 -DryRun             # 只跑门禁 + 看会推什么，不上传
#       .\tools\dev\sync-github.ps1 -SkipGate -SkipGateReason "门禁本身刚修好"
#       .\tools\dev\sync-github.ps1 -UseApi             # 网络回退：走 Git Data API
#
# ── T-291（2026-12-15）：推送方式从 API 改回 `git push` ──────────────────
# 旧版文档与脚本都说"本机 git 协议被阻断（github.com:443 不通），只能用 api.github.com"。
# 这个前提**今天已经不成立**，实测（同一台机器、同一时刻）：
#   · 直连 `git push --dry-run`    5.27s  ✅
#   · 走代理 `git push --dry-run`  6.26s  ✅
#   · 直连 `git ls-remote`         1.73s  ✅
#   · Git Data API 全量上传 215 文件  约 400s（串行、每文件一次 POST /git/blobs、单次往返 1.9s）
# 也就是 **git push 比 API 快约 70 倍**，而且它天然增量、天然携带真实历史。
#
# 所以现在：**默认 `git push`**，`-UseApi` 作为网络再次变差时的兜底。
# 兜底保留 API 路径不是摆设——2026-12-15 之前它确实是唯一能用的路。
#
# ── 为什么同步前必须跑门禁（D-20 教训）──
# pre-commit 钩子只在 `git commit` 时触发。本项目历史上日常不走 `git commit`（走 API 直传），
# 于是 commit 门禁（分层依赖 / 关联文档同步 / HTML 一致性 / 铁律 18 自身）
# 对**真实提交路径从未生效过**。D-20 那轮就是这样把一堆未同步的文档直接推上去的。
# 现在虽然回到了 `git push`，门禁仍在这里再跑一遍——因为 push 可能推的是**若干条早已
# commit 过、当时门禁还很弱**的提交（这次的 13 条就是），推送前复核一次是最后一道闸。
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
    # T-291：`-Message` 已废弃但**必须保留声明**，否则老命令（含文档里的示例、
    # 用户肌肉记忆）会因 [CmdletBinding()] 被判"未知参数"而直接报错。
    # 提交信息来自**本地 git 提交本身**（push 推的是已有 commit），
    # 传了它也不会被用上——所以下面显式警告，绝不允许"以为改了、其实没改"。
    [string]$Message = "",
    # T-259：-SkipGate 必须带理由（-SkipGateReason "..."），否则拒绝执行。
    # 用户 2026-12-13："不需要给我们开发中太多自定义的空间"。
    # 一个可以静默按下的开关等于没有门禁——按下它的成本是零，事后也查不到谁按的、为什么。
    [switch]$SkipGate,
    [string]$SkipGateReason = "",
    # T-291：只演练、不上传。为什么必须加它：
    # 我在验证参数守卫时直接跑了带 -SkipGate 的命令，结果它绕过门禁**一路走到真上传**，
    # 差一点就对着远端推了一次没人要求推的东西（D-38：只在用户明说时才推）。
    # 教训与 T-261 同源——"想验证它拒绝坏参数"的手段本身，不该具备执行副作用的能力。
    [switch]$DryRun,
    # T-291：网络回退。git push 走不通时（代理断流 / 443 被拦 / schannel 报错）
    # 改走 Git Data API（git_push_history.py，已修好增量）。
    [switch]$UseApi
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root

# T-291：用了就明确告知"没生效"，而不是默默吞掉（D-46 同源判据：
# "我以为它生效了"和"它真的生效了"是两件事）。
if (-not [string]::IsNullOrWhiteSpace($Message)) {
    Write-Warning "-Message 已废弃，本次忽略：$Message"
    Write-Warning "  现在提交信息来自本地 git 提交（按 git log 逐条重建）。"
    Write-Warning "  想改推送说明，请先 git commit 一条带该信息的提交。"
}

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

    # [6] T-288 步骤 3：原「自测不污染用户数据」检查已删除。
    # 它验证「自测改皮肤/尺寸 → 写备份 → 强杀后下次启动还原」，而皮肤、尺寸
    # 与备份还原代码都随 PetModel 删除了。现在的自测不改用户任何设置。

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
    if ($DryRun) {
        # -DryRun 只演练到"列出要推什么"为止，不需要真令牌。
        Write-Host "  [DryRun] 未找到令牌文件，但演练模式不需要令牌，继续。" -ForegroundColor DarkYellow
        $env:GH_TOKEN = "dry-run-placeholder"
    } else {
        throw "未找到令牌文件。请把 GitHub 令牌（repo 权限）写入以下任一文件后重试：`n  $($tokenCandidates -join "`n  ")"
    }
} else {
    $token = (Get-Content $tokenFile -Raw).Trim()
    if (-not $token) { throw "令牌文件为空：$tokenFile" }
    $env:GH_TOKEN = $token
}

# ── T-291：推送主体 ───────────────────────────────────────────────────
# 默认 `git push`；`-UseApi` 时走 Git Data API（增量）。
#
# 为什么默认改成 git push（2026-12-15 实测，见文件头）：
#   git push 5.27s  vs  API 全量 400s  —— 快约 70 倍，且天然增量、天然带真实历史。
# 为什么仍保留 API 路径：
#   这条路在 2026-12-15 之前是唯一能用的，网络再变差时还得靠它。
#   两个脚本的取舍见 docs/dev/WORKFLOW.md「两个脚本，用途不同」。
#
# 令牌只给 API 路径用（git push 用 credential.helper=store 里已有的凭据，
# 与 GH_TOKEN 无关）。所以 API 令牌缺失时不再影响默认路径——旧版是硬失败。

$beforeSha = (git rev-parse HEAD 2>$null)
if ($LASTEXITCODE -ne 0) { throw "无法读取本地 HEAD（不是 git 仓库？）" }

if ($UseApi) {
    # ── API 路径（增量，T-290 修好指纹判断）──
    if (-not $token) {
        throw "使用 -UseApi 需要令牌。请写入以下任一文件后重试：`n  $($tokenCandidates -join "`n  ")"
    }
    $env:GH_TOKEN = $token
    Write-Host "── 推送方式：Git Data API（增量）─────────────────" -ForegroundColor Cyan
    $syncArgs = @((Join-Path $PSScriptRoot 'git_push_history.py'), '.', '-b', 'main')
    if ($DryRun) { $syncArgs += '--dry-run' }
    python @syncArgs
    $syncExit = $LASTEXITCODE
    if ($DryRun) {
        Write-Host "  [DryRun] 流程演练结束（退出码 $syncExit，不做成败判定）。" -ForegroundColor DarkYellow
        $global:LASTEXITCODE = 0
        exit 0
    }
    if ($syncExit -eq 3) {
        # 退出码 3 = 历史完全分叉，增量脚本拒绝覆盖（它不替用户做破坏性决定）。
        Write-Host ""
        Write-Host "❌ 远端与本地没有任何一条提交内容相同，历史完全分叉。" -ForegroundColor Red
        Write-Host "   这是破坏性操作，脚本不会替你做决定。确认要用本地历史覆盖远端时，手工执行："
        Write-Host "     `$env:GH_TOKEN = (Get-Content `$env:USERPROFILE\.workbuddy\deskmate-gh-token -Raw).Trim()"
        Write-Host "     python tools\dev\git_push_history.py . --allow-force"
        throw "同步被拒绝（历史分叉，需人工确认）"
    }
    if ($syncExit -ne 0) { throw "同步失败（退出码 $syncExit）" }
} else {
    # ── 默认路径：git push ──
    Write-Host "── 推送方式：git push ────────────────────────────" -ForegroundColor Cyan

    # 先看清要推什么，免得"推完了才发现推错分支/推了不该推的"
    $branch = (git rev-parse --abbrev-ref HEAD).Trim()
    if ($branch -ne 'main') {
        Write-Warning "当前在分支 '$branch'，不是 main。推的是 $branch → origin/$branch"
    }

    # 增量清单（只读，零副作用）
    $pending = @(git rev-list --count "origin/$branch..HEAD" 2>$null)
    if ($LASTEXITCODE -eq 0 -and $pending.Count -gt 0) {
        Write-Host "  待推 $($pending[0]) 条提交 → origin/$branch"
    }

    # ── git 调用的统一包装 ──────────────────────────────────────────────
    # PowerShell 5.1 在 `$ErrorActionPreference='Stop'` 下，**原生命令往 stderr 写一行
    # 也算致命错误**（NativeCommandError）。而 git 恰恰把正常进度（"To https://..."、
    # "remote: Resolving deltas..."）写在 stderr——于是"推送成功"会被判定为"脚本崩溃"。
    #
    # 这个坑本轮实测踩到两次：`2>&1 | Out-String` 也不行，因为管道建成之前错误就抛了。
    # 唯一可靠做法：**在调用期间临时把错误策略放宽**，调用完立刻恢复，
    # 然后用 `$LASTEXITCODE`（原生命令的唯一真实判据）决定成败。
    # 不能用 try/finally 之外的写法——恢复必须无条件执行，否则后面的门禁全部静默失效。
    function Invoke-Git {
        param([Parameter(ValueFromRemainingArguments = $true)][string[]]$GitArgs)
        $saved = $ErrorActionPreference
        $ErrorActionPreference = 'Continue'
        try {
            $out = & git @GitArgs 2>&1 | ForEach-Object { "$_" }
            return @{ ExitCode = $LASTEXITCODE; Output = ($out -join "`n") }
        } finally {
            $ErrorActionPreference = $saved
        }
    }

    if ($DryRun) {
        # --dry-run 真的不发数据包，只做握手与 ref 比较。
        $r = Invoke-Git push --dry-run origin "HEAD:refs/heads/$branch"
        Write-Host $r.Output.Trim()
        Write-Host "  [DryRun] git push 演练结束（退出码 $($r.ExitCode)，未上传任何数据）。" -ForegroundColor DarkYellow
        $global:LASTEXITCODE = 0
        exit 0
    }

    # 计时：日志里留下真实耗时，下次判断"变慢了"时有基线可对
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $r = Invoke-Git push origin "HEAD:refs/heads/$branch"
    $pushExit = $r.ExitCode
    $sw.Stop()
    Write-Host $r.Output.Trim()
    Write-Host ("  耗时 {0:N1}s" -f $sw.Elapsed.TotalSeconds)

    if ($pushExit -ne 0) {
        Write-Host ""
        Write-Host "❌ git push 失败（退出码 $pushExit）。" -ForegroundColor Red
        Write-Host "   若报错含 schannel / SSL_read / timed out / connection reset，属链路问题，可改用 API 路径："
        Write-Host "     .\tools\dev\sync-github.ps1 -UseApi"
        throw "推送失败"
    }
    Write-Host "✅ 已推送到 origin/$branch" -ForegroundColor Green
}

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
