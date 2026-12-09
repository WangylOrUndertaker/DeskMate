# 分支管理：创建 / 合并开发分支
# 用法：
#   .\tools\dev\branch.ps1 -New T-205 calendar-summary [-Type feature]
#   .\tools\dev\branch.ps1 -Merge T-205 calendar-summary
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

switch ($Action) {
    'New' {
        git checkout main 2>$null
        if ($LASTEXITCODE -ne 0) { throw "无法切换到 main（仓库尚未有提交？）" }
        git checkout -b $branch
        Write-Host "✅ 已创建并切换到分支：$branch" -ForegroundColor Green
    }
    'Merge' {
        git checkout main
        git merge --no-ff $branch -m "$($Type)($Id): merge $Slug"
        if ($LASTEXITCODE -ne 0) { throw "合并失败，请解决冲突后重试" }
        Write-Host "✅ 已合并 $branch -> main" -ForegroundColor Green
        Write-Host "下一步：python tools\dev\github_sync.py . -m ""$($Type)($Id): <描述>""" -ForegroundColor Cyan
    }
}
