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
        if ((Invoke-Git @('merge', '--no-ff', $branch, '-m', "$($Type)($Id): merge $Slug")) -ne 0) {
            throw "合并失败，请解决冲突后重试"
        }
        Write-Host "✅ 已合并 $branch -> main" -ForegroundColor Green
        Write-Host "下一步：python tools\dev\github_sync.py . -m ""$($Type)($Id): <描述>""" -ForegroundColor Cyan
    }
}
