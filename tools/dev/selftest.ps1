# 自测：构建 + 运行 --selftest + 断言与退出码（D-89 三档分层 + 真定向 + 环境按日摊销）
#
# ── 分级（D-89 / T-971 重写，源 T-221 用户提出）──────────────────────────
# 用户原话："修改了什么内容，就测什么地方……一天可以测一次全部功能，不要每次都全测"。
#
# 三档（事实源 tools/dev/assertion_registry.py）：
#   A 档核心契约 18 条：任何产品代码改动必跑（静默失效兜底，一条不丢）。
#   B 档影响触发 13 条：改到对应代码才跑。
#   必跑集 = A 档 ∪ 改动命中的 B 档；碰串行区/共享接线 → 升级全量。
#
# 真定向（D-89 修）：--only 现在**真跳过执行**（C++ 侧裁剪，core 恒跑），
#   不再"内部全跑只收窄校验"。旧 -Only 是假定向，本轮废除该限制。
#
# 环境按日摊销（D-89）：无控制台/单实例两项（~12s）当日首次跑、当日复用，
#   结论落 build-ninja/.envcheck-passed（日期+环境相关代码指纹）。
#
# 用法：
#   .\tools\dev\selftest.ps1                 # 自动定向（按 git 改动推导必跑集）+ 环境当日复用
#   .\tools\dev\selftest.ps1 -Full           # 全量 E1~E80 + 环境实跑（串行区/发版/架构变更）
#   .\tools\dev\selftest.ps1 -Only E28,E29   # 真定向：core 恒跑 + 指定断言（跳过环境）
#   .\tools\dev\selftest.ps1 -Quick          # 自动定向但跳过环境检查（日常改完就测）
#   python tools/dev/plan-tests.py           # 让它告诉你该跑哪几条
[CmdletBinding()]
param(
    [ValidateSet('Release','Debug')][string]$Config = 'Release',
    # 跳过环境类检查（无控制台 / 单实例）。行为断言照跑。
    [switch]$Quick,
    # 全量：跑全部活跃断言 + 环境实跑。串行区/发版/架构变更用。
    [switch]$Full,
    # 真定向：只跑 core + 这些编号（逗号分隔，如 E28,E29）。跳过环境检查。
    [string[]]$Only = @()
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root

# 注册表 = 断言唯一事实源（D-89）。档位/必跑集/退役都从这里取，不各抄一份。
$regPy = Join-Path $PSScriptRoot 'assertion_registry.py'
function Get-Registry([string]$cmd, [string[]]$files) {
    $args = @($regPy, $cmd) + $files
    $out = & python @args 2>$null
    return ($out -join '').Trim()
}
$activeStr = Get-Registry 'active' @()
$MaxAssertion = [int](Get-Registry 'max' @())
$activeEs = @($activeStr -split ',' | ForEach-Object { [int]($_ -replace '^E','') })
# A 档核心契约（无改动时 required_set 返回的就是 core）——用于定向时区分 core/B 档。
$coreEs = @((Get-Registry 'required' @()) -split ',' | ForEach-Object { [int]($_ -replace '^E','') })

# -Only 与 -Full 互斥
if ($Only.Count -gt 0 -and $Full) { throw "-Only 与 -Full 互斥：定向只跑子集，全量跑全部。" }

# 解析 -Only 编号
$wantEs = @()
if ($Only.Count -gt 0) {
    foreach ($item in $Only) {
        foreach ($s in ($item -split ',')) {
            $t = $s.Trim().ToUpper() -replace '^E', ''
            if ($t -match '^\d+$') { $wantEs += [int]$t }
            elseif ($t -ne '') { throw "无法识别的断言编号：$s（应为 E1~E$MaxAssertion）" }
        }
    }
    if ($wantEs.Count -eq 0) { throw "-Only 没有解析出任何有效编号" }
    foreach ($e in $wantEs) {
        if ($e -lt 1 -or $e -gt $MaxAssertion) { throw "断言编号越界：E$e（有效范围 E1~E$MaxAssertion）" }
    }
}

# 推导必跑集（按 git 改动）。-Full → 全量；-Only → core+指定；否则注册表 required_set。
$changedFiles = @()
try {
    $changedFiles = @(& git -c core.quotepath=false diff --name-only -z HEAD 2>$null) -split "`0" | Where-Object { $_ }
    $changedFiles += @(& git -c core.quotepath=false ls-files --others --exclude-standard -z 2>$null) -split "`0" | Where-Object { $_ }
    $changedFiles += @(& git -c core.quotepath=false diff --name-only -z main...HEAD 2>$null) -split "`0" | Where-Object { $_ }
} catch { }
$changedFiles = @($changedFiles | Select-Object -Unique)

if ($Full) {
    $runEs = $activeEs
    $scopeLabel = 'FULL'
} elseif ($wantEs.Count -gt 0) {
    # 真定向：core 恒跑 + 指定（C++ 侧也会强制 core，这里取并集用于校验）
    $runEs = @($coreEs + $wantEs | Select-Object -Unique | Sort-Object)
    $scopeLabel = ($runEs | ForEach-Object { "E$_" }) -join ','
} else {
    $reqStr = Get-Registry 'required' $changedFiles
    $runEs = @($reqStr -split ',' | ForEach-Object { [int]($_ -replace '^E','') })
    $isSerial = (Get-Registry 'serial' $changedFiles) -eq '1'
    $scopeLabel = if ($isSerial) { 'FULL' } else { ($runEs | ForEach-Object { "E$_" }) -join ',' }
}

# D-120/T-1003：构建独立自测 exe（deskmate-selftest），不再构建产品 DeskMate 来跑自测。
& (Join-Path $PSScriptRoot 'build.ps1') -Config $Config -Target deskmate-selftest

# D-120/T-1003：selftest 独立成 deskmate-selftest.exe（产品 exe 不再含测试代码）。
# T-1023（D-133）：测试/工具 exe 统一收进 bin\tools\（产品运行目录 bin\ 只放 DeskMate.exe + Qt 运行库）。
$bldDir = if ($Config -eq 'Debug') { 'build-debug' } else { 'build-ninja' }
$exe = "$bldDir\bin\tools\deskmate-selftest.exe"
if (-not (Test-Path $exe)) { throw "未找到可执行文件：$exe（先构建 deskmate-selftest 目标）" }

$logFile = Join-Path $env:TEMP ('deskmate-selftest-' + $PID + '.log')
if (Test-Path $logFile) { Remove-Item $logFile -Force -Confirm:$false }

$env:QT_FORCE_STDERR_LOGGING = '1'
# T-1023（D-133）：测试 exe 在 bin\tools\，Qt 运行库与插件仍在 bin\。
# 把产品运行目录（绝对路径）放进子进程 PATH：Windows 的 DLL 搜索与 Qt 的插件查找都认它；
# 另设 QT_PLUGIN_PATH 指向 bin\（platforms\qwindows.dll 等），避免出现「找不到平台插件」。
$binAbs = (Resolve-Path (Join-Path $root "$bldDir\bin")).Path
$env:PATH = "$binAbs;$env:PATH"
$env:QT_PLUGIN_PATH = $binAbs
# QML 模块（QtQuick.2 / QtQuick/Controls.2 / QtQuick/Layouts / QtQuick/Window.2 等）
# 与 Qt 运行库一起部署在 bin\ 下（qtdeploy 的布局：bin\QtQuick.2、bin\QtQuick\...）。
# exe 在 bin\tools\ 时 Qt 不会自动往上一级找 QML 导入目录，必须显式把 bin\ 加进导入路径，
# 否则 QQmlApplicationEngine 会报 module "QtQuick.Layouts" is not installed 并 exit(-1)。
$env:QML2_IMPORT_PATH = $binAbs
$prevEap = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
$exeArgs = @('--log', $logFile)
# 真定向：传 --only 让 C++ 真跳过非选中断言（core 恒跑）。全量不传。
# 只传 B 档部分（core 由 C++ 恒跑）；B 档为空则不传 --only（C++ 跑 core，等价）。
if (-not $Full) {
    $bOnly = @($runEs | Where-Object { $coreEs -notcontains $_ })
    if ($bOnly.Count -gt 0) {
        $exeArgs += @('--only', (($bOnly | ForEach-Object { "E$_" }) -join ','))
    }
}
& $exe @exeArgs 2>&1 | Out-Null
$code = $LASTEXITCODE
$ErrorActionPreference = $prevEap

if (-not (Test-Path $logFile)) { throw "未生成日志文件：$logFile（--log 参数未生效）" }
$out = Get-Content $logFile -Encoding UTF8
$out | ForEach-Object { Write-Host $_ }

if ($code -eq 2 -or ($out -join '') -match 'ABORTED: 已有 DeskMate 实例在运行') {
    throw "自测被单实例机制拦下：已有 DeskMate 进程在运行。先执行 Get-Process DeskMate | Stop-Process -Force 再重试。"
}

$failed = $false
# 校验必跑集每条都 PASS（定向模式下未选中的会打 SKIP，不在必跑集里，不校验）。
foreach ($e in $runEs) {
    $line = $out | Where-Object { $_ -match "E$e\b" }
    $joined = $line -join ''
    if (-not $line -or ($joined -notmatch 'PASS')) {
        Write-Host "❌ E$e 未 PASS" -ForegroundColor Red; $failed = $true
    }
}
if ($code -ne 0) { Write-Host "❌ 退出码非 0：$code" -ForegroundColor Red; $failed = $true }
if ($failed) { throw "自测未通过（完整日志：$logFile）" }

# ── 环境检查（D-89 按日摊销）──────────────────────────────────────────
# -Quick / -Only 跳过；-Full 强制实跑；默认当日复用（check-gate envcheck 判）。
$envOk = $true
if (-not $Quick -and $wantEs.Count -eq 0) {
    Write-Host "── 环境检查（D-89 按日摊销，-Quick/-Only 跳过）──────────────" -ForegroundColor Cyan
    $envArgs = @((Join-Path $PSScriptRoot 'check-gate.py'), 'envcheck')
    if ($Full) { $envArgs += '--force' }
    & python @envArgs
    if ($LASTEXITCODE -ne 0) { $envOk = $false }
}

# 关联文档同步 / UI 规范 / 脚本 / 意图覆盖 / 能力对账 / 命令表 / 锚点 / HTML（便宜，恒跑）
$hooksPath = git config --get core.hooksPath
if ($hooksPath -ne 'tools/dev/hooks') {
    git config core.hooksPath tools/dev/hooks
    Write-Host "已启用提交门禁：core.hooksPath = tools/dev/hooks" -ForegroundColor Yellow
}
python (Join-Path $PSScriptRoot 'check-doc-sync.py') $root
if ($LASTEXITCODE -ne 0) { throw "关联文档失同步，见上方 check-doc-sync 输出" }
python (Join-Path $PSScriptRoot 'check-ui-spec.py') $root
if ($LASTEXITCODE -ne 0) { throw "UI 设计规范违规，见上方 check-ui-spec 输出" }
python (Join-Path $PSScriptRoot 'check-text-id.py') $root
if ($LASTEXITCODE -ne 0) { throw "文案 key 化违规（D-112），见上方 check-text-id 输出" }
python (Join-Path $PSScriptRoot 'check-scripts.py') --quiet
if ($LASTEXITCODE -ne 0) { throw "脚本检查未通过（语法/摘要/参数守卫），见上方 check-scripts 输出" }
python (Join-Path $PSScriptRoot 'check-intent-coverage.py')
if ($LASTEXITCODE -ne 0) { throw "意图触发词覆盖不足，见上方 check-intent-coverage 输出" }
python (Join-Path $PSScriptRoot 'check-capability-sync.py')
if ($LASTEXITCODE -ne 0) { throw "能力声明漂移，见上方 check-capability-sync 输出" }
python (Join-Path $PSScriptRoot 'check-command-table.py')
if ($LASTEXITCODE -ne 0) { throw "命令协议表与代码不一致，见上方 check-command-table 输出" }
python (Join-Path $PSScriptRoot 'check-guide-anchors.py')
if ($LASTEXITCODE -ne 0) { throw "操作指引文件位置与代码不一致，见上方 check-guide-anchors 输出" }
python (Join-Path $PSScriptRoot 'gen-html-docs.py') --check
if ($LASTEXITCODE -ne 0) { throw "HTML 文档过期，执行：python tools/dev/gen-html-docs.py" }

if (-not $envOk) { throw "环境检查未通过（无控制台/单实例），见上方输出" }

$scopeShow = if ($scopeLabel -eq 'FULL') { "E1~E$MaxAssertion 全量" } else { $scopeLabel }
if ($Quick -or $wantEs.Count -gt 0) {
    Write-Host "✅ 快速/定向自测通过：$scopeShow 全 PASS，退出码 0，文档同步、UI 规范、意图覆盖（环境检查已跳过/摊销）" -ForegroundColor Green
} else {
    Write-Host "✅ 自测通过：$scopeShow 全 PASS，退出码 0，环境检查（当日摊销），文档同步，UI 规范，HTML 文档最新，提交门禁启用" -ForegroundColor Green
}

# 自测通过标记（D-89）：记内容指纹 + 本次通过集 scope。
# check-gate selftest 验"指纹一致 + 必跑集 ⊆ scope"。指纹算法（T-258）一条不改。
$stampDir = Join-Path $root 'build-ninja'
if (Test-Path $stampDir) {
    $stamp = Join-Path $stampDir '.selftest-passed'
    $digest = (python (Join-Path $PSScriptRoot 'check-gate.py') digest) 2>$null
    if (-not $digest) { $digest = 'unknown' }
    $stampLines = @(
        "自测通过  $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')  digest=$digest",
        "scope=$scopeLabel"
    )
    $stampLines | Set-Content $stamp -Encoding UTF8
    Write-Host "已写入自测通过标记（指纹+通过集）：$stamp（digest=$digest scope=$scopeLabel）" -ForegroundColor DarkGray
}
if (Test-Path $logFile) { Remove-Item $logFile -Force -Confirm:$false }
