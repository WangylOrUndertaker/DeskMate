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

if ($Id -notmatch '^T-\d{3,4}$') { throw "任务 ID 格式错误：$Id（应为 T-### 或 T-####）" }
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

# 3) 任务卡（T-962/D-83：强制——feature 分支提交必须有卡，check-task-card 无卡即拒）
#    自动生成骨架：paths_allow 先按 Layer 给默认目录，开发者按实际改动面补全。
$cardDir = 'docs\dev\tasks'
if (-not (Test-Path $cardDir)) { New-Item -ItemType Directory -Path $cardDir -Force | Out-Null }
$cardPath = Join-Path $cardDir "$Id.md"
if (-not (Test-Path $cardPath)) {
    # 按层给默认白名单（开发者须按实际改动面补全，越界文件门禁会拒）
    $layerDir = switch ($Layer) {
        '能力' { 'features/**' }
        '集成' { 'integration/**' }
        '内核' { 'core/**' }
        '平台' { 'platform/**' }
        '表现' { 'ui/qml/**' }
        '构建' { 'CMakeLists.txt' }
        '流程' { 'tools/dev/**' }
        default { 'features/**' }
    }
    $cardContent = @"
---
id: $Id
paths_allow:
  - $layerDir
  - docs/dev/TASKS.md
  - docs/test/DELIVERY.md
---
# $Id $Title

> 任务卡（T-962/D-83 强制）。paths_allow 是允许修改的路径 glob，
> check-task-card.py 比对暂存区 diff，越界即拒。按实际改动面补全白名单。
> 串行区文件（CMakeLists/AppCore/Bootstrap/TASKS/GUIDE/DIRECTIVES/DELIVERY）
> 同一时刻只一个任务改（WORKFLOW §六规则2）。

## 验收标准
<可自动化的判定条件>
"@
    Set-Content $cardPath -Value $cardContent -Encoding UTF8
    Write-Host "✅ 任务卡已生成：$cardPath（按实际改动面补全 paths_allow）" -ForegroundColor Green
} else {
    Write-Host "任务卡已存在，跳过：$cardPath" -ForegroundColor Yellow
}

# 4) 分支
& (Join-Path $PSScriptRoot 'branch.ps1') -Action New -Id $Id -Slug $Slug -Type feature
Write-Host "`n下一步：补全任务卡 paths_allow -> 填需求单验收 -> 评审 -> 开发 -> .\tools\dev\selftest.ps1" -ForegroundColor Cyan
