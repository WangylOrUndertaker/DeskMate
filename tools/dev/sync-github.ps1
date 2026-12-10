# 一键同步代码到 GitHub（铁律 4 的执行点）
# 用法：.\tools\dev\sync-github.ps1 -Message "feat: xxx"
#       .\tools\dev\sync-github.ps1                      # 使用默认提交信息
# 令牌从 %USERPROFILE%\.workbuddy\spiritpet-gh-token 读取（仓库之外，不会入库）。
# 本机 git push 被网络策略阻断，只能走 GitHub Git Data API（github_sync.py）。
param(
    [string]$Message = "chore: 同步工作区最新状态"
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root

$tokenFile = Join-Path $env:USERPROFILE '.workbuddy\spiritpet-gh-token'
if (-not (Test-Path $tokenFile)) {
    throw "未找到令牌文件：$tokenFile。请把 GitHub 令牌（repo 权限）写入该文件后重试。"
}
$token = (Get-Content $tokenFile -Raw).Trim()
if (-not $token) { throw "令牌文件为空：$tokenFile" }

$env:GH_TOKEN = $token
python (Join-Path $PSScriptRoot 'github_sync.py') . -b main -m $Message
if ($LASTEXITCODE -ne 0) { throw "同步失败（退出码 $LASTEXITCODE）" }
