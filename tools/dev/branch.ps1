# 分支管理：创建 / 合并开发分支
# 用法：
#   .\tools\dev\branch.ps1 -New T-205 calendar-summary [-Type feature]
#   .\tools\dev\branch.ps1 -Merge T-205 calendar-summary
[CmdletBinding()]
# 位置有讲究：[CmdletBinding()] 必须在 param(...) 之前。写在之后时
# PowerShell 静默忽略它（不报错、不生效），未声明的参数照样被丢弃。
# 证据不是"门禁跑完了"，而是"未知参数被拒绝"（T-261 / D-48）。
param(
    [Parameter(Mandatory=$true)][ValidateSet('New','Merge')][string]$Action,
    [Parameter(Mandatory=$true)][string]$Id,
    [Parameter(Mandatory=$true)][string]$Slug,
    [string]$Type = 'feature'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root

# 分支名校验：类型/T-###-slug，slug 仅允许小写字母数字与连字符
if ($Id -notmatch '^T-\d{3}$') { throw "任务 ID 格式错误：$Id（应为 T-###）" }
if ($Slug -notmatch '^[a-z0-9-]+$') { throw "slug 格式错误：$Slug（仅小写字母/数字/连字符）" }
$branch = "$Type/$Id-$Slug"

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

        # 只提示"本地提交是终点"。**不要在这里提示推送**——
        # D-38 明确「任务完成不构成推送理由」，而脚本的输出本身就是一种暗示。
        Write-Host "本轮到此结束（本地 commit 即交付终点）。推送 GitHub 需用户明确指令（D-38）。" -ForegroundColor DarkGray
    }
}
