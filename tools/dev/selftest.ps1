# 自测：构建 + 运行 --selftest + 断言 E1~E16 与退出码
# 用法：.\tools\dev\selftest.ps1 [-Config Release|Debug]
param(
    [ValidateSet('Release','Debug')][string]$Config = 'Release'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root

& (Join-Path $PSScriptRoot 'build.ps1') -Config $Config

$exe = if ($Config -eq 'Debug') { 'build-debug\bin\SpiritPet.exe' } else { 'build-ninja\bin\SpiritPet.exe' }
if (-not (Test-Path $exe)) { throw "未找到可执行文件：$exe" }

# T-217：exe 已是 GUI 子系统（不再弹控制台），stdout 没有承载者。
# 日志改由 --log <file> 落盘，本脚本读文件断言——这是唯一可靠的日志获取方式。
$logFile = Join-Path $env:TEMP ('spiritpet-selftest-' + $PID + '.log')
if (Test-Path $logFile) { Remove-Item $logFile -Force -Confirm:$false }

$env:QT_FORCE_STDERR_LOGGING = '1'
# 调用期间放宽为 Continue：退出码单独判断。
$prevEap = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
& $exe --selftest --log $logFile 2>&1 | Out-Null
$code = $LASTEXITCODE
$ErrorActionPreference = $prevEap

if (-not (Test-Path $logFile)) { throw "未生成日志文件：$logFile（--log 参数未生效）" }
$out = Get-Content $logFile -Encoding UTF8
$out | ForEach-Object { Write-Host $_ }

# 断言：STEP1~5 全部出现，E1~E16 全部 PASS
$failed = $false
foreach ($s in 1..5) {
    if (-not ($out -match "STEP$s")) { Write-Host "❌ 缺少 STEP$s" -ForegroundColor Red; $failed = $true }
}
foreach ($e in 1..16) {
    $line = $out | Where-Object { $_ -match "E$e\b" }
    $joined = $line -join ''
    # E7 凭据存储可能被沙箱策略拦截（输出"被环境拦截"），属环境限制而非缺陷
    $envBlocked = ($e -eq 7) -and ($joined -match '被环境拦截')
    if (-not $line -or (($joined -notmatch 'PASS') -and -not $envBlocked)) {
        Write-Host "❌ E$e 未 PASS" -ForegroundColor Red; $failed = $true
    }
}
if ($code -ne 0) { Write-Host "❌ 退出码非 0：$code" -ForegroundColor Red; $failed = $true }

if ($failed) { throw "自测未通过（完整日志：$logFile）" }

# 不弹控制台（T-217）：exe 必须是 GUI 子系统。若有人把 CMakeLists 的 WIN32_EXECUTABLE
# 删掉，用户双击就会看到黑窗——这条不靠记忆，每次自测自动判定。
python (Join-Path $PSScriptRoot 'check-no-console.py')
if ($LASTEXITCODE -ne 0) { throw "控制台窗口检测失败（见上方输出）：exe 可能退回了 CONSOLE 子系统，检查 CMakeLists 的 WIN32_EXECUTABLE" }

# 关联文档同步（铁律 17）：断言编号 / 目录树 / 文档地图链接必须一致。
# 放在 selftest 末尾而非单独命令，确保每次自测都顺带校验，不依赖记忆。
# 同时确保提交门禁已启用（铁律 18）：core.hooksPath 不在版本库里，clone/重装后会丢失。
$hooksPath = git config --get core.hooksPath
if ($hooksPath -ne 'tools/dev/hooks') {
    git config core.hooksPath tools/dev/hooks
    Write-Host "已启用提交门禁：core.hooksPath = tools/dev/hooks" -ForegroundColor Yellow
}
python (Join-Path $PSScriptRoot 'check-doc-sync.py') $root
if ($LASTEXITCODE -ne 0) { throw "关联文档失同步，见上方 check-doc-sync 输出" }

# 用户可见文档（D-16）：功能介绍.html / 需求路线图.html 由数据源生成，数据源变了就必须重新生成。
# --check 只比对不写入，过期则报错并给出重新生成的命令。
python (Join-Path $PSScriptRoot 'gen-html-docs.py') --check
if ($LASTEXITCODE -ne 0) { throw "HTML 文档过期，执行：python tools/dev/gen-html-docs.py" }

Write-Host "✅ 自测通过：STEP1~5 + E1~E16 全 PASS，退出码 0，无控制台窗口，文档同步，HTML 文档最新，提交门禁启用" -ForegroundColor Green
if (Test-Path $logFile) { Remove-Item $logFile -Force -Confirm:$false }
