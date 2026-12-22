# 分支管理：创建 / 合并开发分支（合并成功后**自动推送 GitHub**，D-71）
# 用法：
#   .\tools\dev\branch.ps1 -Action New  -Id T-205 -Slug calendar-summary [-Type feature]
#   .\tools\dev\branch.ps1 -Action Merge -Id T-205 -Slug calendar-summary
#   .\tools\dev\branch.ps1 -Action Merge -Id T-205 -Slug calendar-summary -NoPush
#   （-NoPush 必须配 -NoPushReason，铁律 20）
[CmdletBinding()]
# 位置有讲究：[CmdletBinding()] 必须在 param(...) 之前。写在之后时
# PowerShell 静默忽略它（不报错、不生效），未声明的参数照样被丢弃。
# 证据不是"门禁跑完了"，而是"未知参数被拒绝"（T-261 / D-48）。
param(
    [Parameter(Mandatory=$true)][ValidateSet('New','Merge')][string]$Action,
    [Parameter(Mandatory=$true)][string]$Id,
    [Parameter(Mandatory=$true)][string]$Slug,
    [string]$Type = 'feature',
    # T-291b（D-71）：推送已并入本脚本的 Merge 流程，"不推"因此成了**一个需要理由的例外**，
    # 而不是默认行为。铁律 20：任何放行开关都必须带 ≥6 字理由，否则拒绝执行。
    # 什么时候真的需要它：本机没网 / 只想先看本地合并结果 / 远端正在被别的机器推。
    [switch]$NoPush,
    [string]$NoPushReason = ""
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root

# 分支名校验：类型/T-###-slug，slug 仅允许小写字母数字与连字符
if ($Id -notmatch '^T-\d{3,4}$') { throw "任务 ID 格式错误：$Id（应为 T-### 或 T-####）" }
if ($Slug -notmatch '^[a-z0-9-]+$') { throw "slug 格式错误：$Slug（仅小写字母/数字/连字符）" }
$branch = "$Type/$Id-$Slug"

# ── 参数前置校验（必须在任何破坏性操作之前）──────────────────────
# T-291b 负向验证暴露的顺序缺陷：`-NoPush` 缺理由的校验原先写在合并**之后**，
# 于是"参数写错了"要等分支已经合并、已经删掉才被告知（实测：报错信息是
# 「找不到分支」而不是「缺 -NoPushReason」，因为我用一个不存在的分支去试，
# 先撞上的是分支定位）。两个后果都不该接受：
#   ① 用户的参数错误应当在动手前就被拒绝；
#   ② 更糟的是分支已被删——参数错误导致了不可逆的副作用。
# 判据：**校验与它保护的副作用之间不能夹任何有副作用的步骤**（与 D-46 同源）。
if ($NoPush -and (-not $NoPushReason -or $NoPushReason.Trim().Length -lt 6)) {
    Write-Host ""
    Write-Host '❌ -NoPush 必须同时给出 -NoPushReason "至少 6 字的原因"。' -ForegroundColor Red
    Write-Host "   理由会打进日志，作为事后审计依据（铁律 20）。"
    Write-Host "   本次未做任何改动（合并/删分支/推送都没有执行）。"
    exit 1
}

function Test-BranchExists([string]$name) {
    # `git branch --list <name>` 命中时输出一行，未命中时输出空
    $out = & git branch --list $name 2>$null
    return [bool]($out | Where-Object { $_.Trim() })
}

# 确保工作区干净（避免分支切换带走未提交改动）
$dirty = git status --porcelain
if ($dirty) { throw "工作区有未提交改动，请先提交或 stash：`n$dirty" }

# T-228 修复：git 把正常提示（"Switched to branch"/"Already on 'main'"）写到 stderr，
# 而本脚本开头设了 $ErrorActionPreference='Stop'，PowerShell 会把 stderr 输出当成
# NativeCommandError 直接终止脚本 —— 结果是 stage 3（建分支）永远跑不完，
# 上一轮 T-226 因此被迫"跳过阶段 3"直接提交到 main（违反 WORKFLOW 第 20 行）。
# 处置：git 调用期间临时降为 'Continue'，改用 $LASTEXITCODE 判成败（本来就该这样判）。
function Invoke-Git {
    param([string[]]$Arguments)
    $prev = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        & git @Arguments 2>&1 | ForEach-Object { Write-Host "  $_" -ForegroundColor DarkGray }
        return $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $prev
    }
}

switch ($Action) {
    'New' {
        if ((Invoke-Git @('checkout', 'main')) -ne 0) { throw "无法切换到 main（仓库尚未有提交？）" }
        if ((Invoke-Git @('checkout', '-b', $branch)) -ne 0) { throw "创建分支失败：$branch" }
        Write-Host "✅ 已创建并切换到分支：$branch" -ForegroundColor Green
    }
    'Merge' {
        if ((Invoke-Git @('checkout', 'main')) -ne 0) { throw "无法切换到 main" }
        # 分支名按 `$Type/$Id-$Slug` 拼，但合并时调用者往往不写 -Type，
        # 默认 'feature' 就会去合并 feature/T-xxx，而实际分支可能是 docs/T-xxx。
        # 2026-12-14 实测踩到：`-Merge T-268 todo-user-notice` 报
        # "feature/T-268-todo-user-notice - not something we can merge"。
        # 修法：按 Id+Slug 在所有类型下找唯一匹配，不靠调用者记类型。
        $actual = $null
        if (-not (Test-BranchExists $branch)) {
            $cands = @(& git branch --list "*/$Id-$Slug" 2>$null |
                       ForEach-Object { $_.Trim().TrimStart('*').Trim() } |
                       Where-Object { $_ })
            if ($cands.Count -eq 1) {
                $actual = $cands[0]
                Write-Host "  （按 $Id-$Slug 定位到分支：$actual）" -ForegroundColor DarkGray
            } elseif ($cands.Count -gt 1) {
                throw "存在多个同 ID 分支，请显式指定 -Type：$($cands -join ', ')"
            } else {
                throw "找不到分支 $branch，也没有任何 */$Id-$Slug"
            }
        } else {
            $actual = $branch
        }
        if ((Invoke-Git @('merge', '--no-ff', $actual, '-m', "$($Type)($Id): merge $Slug")) -ne 0) {
            throw "合并失败，请解决冲突后重试"
        }
        Write-Host "✅ 已合并 $actual -> main" -ForegroundColor Green

        # 合并后删除开发分支（T-288 后补，用户 2026-12-15 指令）。
        #
        # 为什么必须由脚本做，而不是写在清单里靠记性：
        #   用户更早说过「本地分支全部删掉只留 main」（D-64），但那条只记成
        #   一次性决策——`-Merge` 不删、`audit-branches.py` 要手动跑、
        #   没有任何门禁会提。结果 T-285~T-288 四个分支在 main 上躺了四轮，
        #   直到用户点名才被发现。**靠记性的规则等于没有规则。**
        #
        # 用 `-d` 不用 `-D`：`-d` 会让 git 自己拒绝「还有提交没进 main」的分支。
        # 这是第二道闸——万一上面的 merge 只是看似成功，`-d` 会拦下来。
        # 再用 `--is-ancestor` 兜底判定一次，把"为什么不能删"说清楚，
        # 而不是让用户看到 git 那句 "not fully merged" 自己猜。
        $merged = (Invoke-Git @('merge-base', '--is-ancestor', $actual, 'main')) -eq 0
        if (-not $merged) {
            Write-Host "⚠ 分支 $actual 仍有提交未进入 main，**不删除**（请先核实）" -ForegroundColor Yellow
        } elseif ((Invoke-Git @('branch', '-d', $actual)) -eq 0) {
            Write-Host "✅ 已删除开发分支：$actual（本地只剩 main）" -ForegroundColor Green
        } else {
            # 走到这里说明重名或 git 有别的原因拒绝；不静默吞掉。
            Write-Host "⚠ 分支 $actual 删除失败，请手动确认：git branch -d $actual" -ForegroundColor Yellow
        }

        # ── D-71「交付即推送」的自动执行点 ─────────────────────────────
        # 用户 2026-12-15 原话：**「既然每次执行github推送这么快，需要定在流程门禁内，
        # 代码修改完就直接推送github」**。
        #
        # 为什么放在这里，而不是"提醒一下自己去跑"：
        # D-69 已经证明——**只写在文档里、要人主动想起来的规则，等于没有规则**。
        # 本轮之前这里写的是「推送 GitHub 需用户明确指令」，那是 D-38 的措辞；
        # 规则变了，但"由谁在什么时候触发"没变的话，实际行为也不会变
        # （下一轮仍然要有人记得去跑 sync-github.ps1）。所以必须**由脚本自己做**。
        #
        # 为什么放在合并**之后**（而不是提交前）：推送的前提是提交已经进了 main。
        # 开发分支上的中间提交不该被推——那正是 D-38 当初要避免的
        # "改→推→再改→再推"。合并是"这条改动定稿"的时刻，正好是唯一该推的时机。
        #
        # 为什么推送失败**不让脚本崩溃**：分支已经删了、合并已经成了，
        # 此时抛异常只会让人误以为"整轮白干"。推送失败是可重试的**独立失败**，
        # 必须如实报出、给出一键重试命令，但不推翻已完成的部分。
        if ($NoPush) {
            # 理由已在脚本开头前置校验过（那时还没动任何东西）；走到这里说明它合法。
            Write-Warning "已跳过推送（-NoPush）。理由：$NoPushReason"
            Write-Host "   本轮合并已完成，远端暂未更新。补推：.\tools\dev\sync-github.ps1" -ForegroundColor DarkYellow
        } else {
            Write-Host ""
            Write-Host "── 推送到 GitHub（D-71：交付即推送，自动执行）──────" -ForegroundColor Cyan
            $syncScript = Join-Path $PSScriptRoot 'sync-github.ps1'
            if (-not (Test-Path $syncScript)) {
                Write-Host "⚠ 找不到 $syncScript，推送未执行。请手动核对后补推。" -ForegroundColor Yellow
            } else {
                # 用 `&` 在**本进程内**调用（不是新开 powershell.exe）：这样门禁的输出
                # 会连在同一个日志里，且退出码直接可读。
                # 实测确认（2026-12-15）：`&` 调用的 .ps1 里执行 `exit N` **只退出那个
                # 脚本自身，不会结束调用它的脚本**——外层继续执行，`$LASTEXITCODE` 得到 N。
                # 但 `Set-Location` 是**整个 runspace 共享**的，内层改了不恢复就会泄漏给
                # 调用者，所以 sync-github.ps1 的所有退出都走 Exit-Sync（先恢复 cwd 再 exit）。
                $pushOk = $false
                try {
                    & $syncScript
                    $pushOk = ($LASTEXITCODE -eq 0)
                } catch {
                    Write-Host "⚠ 推送脚本抛出异常：$($_.Exception.Message)" -ForegroundColor Yellow
                }
                Write-Host ""
                if ($pushOk) {
                    Write-Host "✅ 本轮交付完成：已合并 main 并推送到 GitHub。" -ForegroundColor Green
                } else {
                    # **不 throw**：合并与分支清理都已成功，把"推送失败"渲染成整轮失败
                    # 会让人重跑一遍合并（而分支已经没了，重跑必然报"找不到分支"）。
                    Write-Host "⚠ 合并与分支清理已完成，但**推送未成功**（详见上面的输出）。" -ForegroundColor Yellow
                    Write-Host "   代码在本地是安全的，远端暂未更新。修好网络后补推即可：" -ForegroundColor Yellow
                    Write-Host "     .\tools\dev\sync-github.ps1" -ForegroundColor Yellow
                    Write-Host "   若报 schannel / SSL_read / 502，先跑 python tools\dev\find-proxy.py 看代理端口。" -ForegroundColor Yellow
                }
            }
        }
    }
}
