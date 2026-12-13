# 新建任务：需求单 + TASKS 条目 + 开发分支，一步到位
# 用法：.\tools\dev\new-task.ps1 -Id T-205 -Title "日历摘要" [-Priority P1] [-Type 功能] [-Layer 能力] [-Source "AI 建议"] [-Slug calendar-summary]
[CmdletBinding()]
# 位置有讲究：[CmdletBinding()] 必须在 param(...) 之前。写在之后时
# PowerShell 静默忽略它（不报错、不生效），未声明的参数照样被丢弃。
# 证据不是"门禁跑完了"，而是"未知参数被拒绝"（T-261 / D-48）。
param(
    [Parameter(Mandatory=$true)][string]$Id,
    [Parameter(Mandatory=$true)][string]$Title,
    [string]$Priority = 'P1',
    [string]$Type = '功能',
    [string]$Layer = '能力',
    [string]$Source = 'AI 建议',
    [string]$Slug
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root

if ($Id -notmatch '^T-\d{3}$') { throw "任务 ID 格式错误：$Id（应为 T-###）" }
if (-not $Slug) {
    # 无 slug 时用任务 ID 代替（标题含中文，不做转拼音）
    $Slug = $Id.ToLower() -replace '-', ''
}

# 1) 需求单
$reqNum = ($Id -replace '^T-', '')
$reqPath = "docs\dev\requirements\REQ-$reqNum-$Slug.md"
if (-not (Test-Path $reqPath)) {
    Copy-Item 'docs\dev\requirements\TEMPLATE.md' $reqPath
    (Get-Content $reqPath -Raw -Encoding UTF8) `
        -replace 'REQ-### <需求标题>', "REQ-$reqNum $Title" `
        -replace '> 对应任务：T-###', "> 对应任务：$Id" `
        -replace '> 优先级：P\?', "> 优先级：$Priority" `
        -replace '> 来源：D-xx（用户指令，见 \[DIRECTIVES\]\(\.\./\.\./DIRECTIVES\.md\)）或 AI 建议', "> 来源：$Source" `
        | Set-Content $reqPath -Encoding UTF8
    Write-Host "✅ 需求单已创建：$reqPath" -ForegroundColor Green
} else {
    Write-Host "需求单已存在，跳过：$reqPath" -ForegroundColor Yellow
}

# 2) TASKS 条目（追加到对应分组的表格末尾）
$tasksPath = 'docs\dev\TASKS.md'
$line = "| $Id | $Title | $Type | $Priority | $Layer | 提出 | 待补充 | — | $Source |"
$content = Get-Content $tasksPath -Raw -Encoding UTF8
if ($content -notmatch [regex]::Escape("| $Id |")) {
    # 插入到"### 缺陷"分组之前（即所有功能分组之后）
    $anchor = '### 缺陷'
    if ($content.Contains($anchor)) {
        $content = $content.Replace($anchor, "$line`n`n$anchor")
    } else {
        $content += "`n$line`n"
    }
    Set-Content $tasksPath -Value $content -Encoding UTF8 -NoNewline
    Write-Host "✅ TASKS 条目已追加：$Id" -ForegroundColor Green
} else {
    Write-Host "TASKS 条目已存在，跳过：$Id" -ForegroundColor Yellow
}

# 3) 分支
& (Join-Path $PSScriptRoot 'branch.ps1') -Action New -Id $Id -Slug $Slug -Type feature
Write-Host "`n下一步：填写需求单验收标准 -> 评审 -> 开发 -> .\tools\dev\selftest.ps1" -ForegroundColor Cyan
