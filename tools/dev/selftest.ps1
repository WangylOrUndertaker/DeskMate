# 自测：构建 + 运行 --selftest + 断言 E1~E31 与退出码
#
# ── 分级（2026-12-10 用户提出，按实测数据设计）──────────────────────────
# 用户原话："修改了什么内容，就测什么地方……一天可以测一次全部功能，不要每次都全测"。
#
# 实测各环节耗时（本机，Release）：
#   --selftest 本体            4.0s   ← E1~E31，改代码就必须跑
#   check-no-console           6.2s   ← 启动子进程看 PE 头 + conhost
#   check-single-instance      5.7s   ← 起两个实例
#   文档/依赖三项              1.0s
#   ─────────────────────────────────
#   完整链路                  16.9s
#
# 结论：贵的是**环境类检查**（35s），不是断言本身。而"我改了个按钮文案"和
# "exe 是不是 GUI 子系统"八竿子打不到。所以分级切在环境检查上：
#
#   -Quick  : 跳过两项环境检查，只跑行为断言（约 5s）  ← 日常改完就测
#   默认     : 全部跑（约 17s）                        ← 提交前 / 每天一次
#
# T-288 步骤 3：E1~E28 → E1~E20；T-917 补 E21~E24；T-934 补 E25。原 28 条里有 11 条只对宠物有意义
#（情绪叠加态、帧动画、拖拽、点击穿透、皮肤、尺寸、气泡窗几何），
# 宠物删除后它们无处可断。替代覆盖见 app/main.cpp 的断言区注释。
# 随之删除的参数：
#   -SkipHeavy  —— 它跳的正是 E11 的皮肤/尺寸切换段，而皮肤与尺寸已随 PetModel 删除。
#                  留着一个只能跳过"不存在的东西"的开关，比没有更容易误导。
#
# 用 -Only 进一步缩小断言范围：由 tools/dev/plan-tests.py 按改动文件推导。
#
# 用法：
#   .\tools\dev\selftest.ps1                                   # 完整（提交前/每天）
#   .\tools\dev\selftest.ps1 -Quick                            # 只跑行为断言
#   .\tools\dev\selftest.ps1 -Quick -Only E9,E11               # 只跑这两条
#   python tools/dev/plan-tests.py                             # 让它告诉你该跑哪几条
[CmdletBinding()]
# 位置有讲究：[CmdletBinding()] 必须在 param(...) 之前。写在之后时
# PowerShell 静默忽略它（不报错、不生效），未声明的参数照样被丢弃。
# 证据不是"门禁跑完了"，而是"未知参数被拒绝"（T-261 / D-48）。
param(
    [ValidateSet('Release','Debug')][string]$Config = 'Release',
    # 跳过环境类检查（无控制台 / 单实例）。行为断言照跑。
    [switch]$Quick,
    # 只断言这些编号（逗号分隔）。空 = 全部。仅与 -Quick 搭配才有意义——
    # 完整模式必须全绿，否则"通过"没有任何保证。
    # ⚠ 用 [string[]]：PowerShell 会把 `-Only E1,E5` 当成数组传入，
    #    声明成 [string] 会得到 "E1 E5"（空格连接），解析必然失败。
    [string[]]$Only = @()
)
$ErrorActionPreference = 'Stop'
# 断言编号上界——单点真源。加断言时只改这一处，注释与越界判定都跟着它走，
# 避免上一次"补了 E28~E31 却漏改 -Only 越界判定"的重复劳动。
# 与 app/selftest.cpp 的 check(N, ...) 最大编号、TESTING.md 断言表末行三者必须一致，
# check-doc-sync.py 会核对。
$MaxAssertion = 31
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root

# -Only 只能与 -Quick 搭配：完整模式断言必须全覆盖，否则会给出虚假的"通过"
if ($Only.Count -gt 0 -and -not $Quick) {
    throw "-Only 必须与 -Quick 一起用。完整模式（不加 -Quick）必须跑全部断言，否则'通过'没有意义。"
}

$wantEs = @()
if ($Only.Count -gt 0) {
    # 兼容两种写法：-Only E1,E5（数组）与 -Only "E1,E5"（单字符串）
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

& (Join-Path $PSScriptRoot 'build.ps1') -Config $Config

$exe = if ($Config -eq 'Debug') { 'build-debug\bin\DeskMate.exe' } else { 'build-ninja\bin\DeskMate.exe' }
if (-not (Test-Path $exe)) { throw "未找到可执行文件：$exe" }

# T-217：exe 已是 GUI 子系统（不再弹控制台），stdout 没有承载者。
# 日志改由 --log <file> 落盘，本脚本读文件断言——这是唯一可靠的日志获取方式。
$logFile = Join-Path $env:TEMP ('deskmate-selftest-' + $PID + '.log')
if (Test-Path $logFile) { Remove-Item $logFile -Force -Confirm:$false }

$env:QT_FORCE_STDERR_LOGGING = '1'
# 调用期间放宽为 Continue：退出码单独判断。
$prevEap = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
$exeArgs = @('--selftest', '--log', $logFile)
& $exe @exeArgs 2>&1 | Out-Null
$code = $LASTEXITCODE
$ErrorActionPreference = $prevEap

if (-not (Test-Path $logFile)) { throw "未生成日志文件：$logFile（--log 参数未生效）" }
$out = Get-Content $logFile -Encoding UTF8
$out | ForEach-Object { Write-Host $_ }

# 单实例拦截防护：若已有 DeskMate 在运行，本进程会秒退（退出码 2、日志只有一行 ABORTED）。
# 这种"看起来跑完了"最容易骗过自动化 —— 必须显式拦下，不能靠命令行里的断言去"恰好失败"。
if ($code -eq 2 -or ($out -join '') -match 'ABORTED: 已有 DeskMate 实例在运行') {
    throw "自测被单实例机制拦下：已有 DeskMate 进程在运行。先执行 Get-Process DeskMate | Stop-Process -Force 再重试。"
}

$failed = $false

# T-288 步骤 3：原来的 STEP1~5 检查已删除。
# 那五步是**宠物路径**的执行轨迹（建设置窗 → 改皮肤 → 改尺寸 → 关窗 → requestQuit），
# 皮肤与尺寸随 PetModel 一起没了，五步都不再输出。
#
# 它原来承担的职责（"自测跑完了，而不是中途崩掉"）转给下面的 E1~E31：
# 少任何一条 E<n> 都会让对应那条报「未 PASS」，所以"跑到一半崩了"照样失败，
# 不需要额外的轨迹检查。**职责要有人接，不能只是删掉。**

# 断言范围：默认 E1~E31（完整模式），-Quick -Only 时只查指定编号。
# ⚠ 这一行逐项遍历的形式被 tools/dev/check-doc-sync.py 用于「断言编号一致性」检查
#    （铁律 17）——它要求这里能解析出最终编号。改动这行结构必须同步 check-doc-sync.py。
$checkEs = if ($wantEs.Count -gt 0) { $wantEs } else { foreach ($e in 1..$MaxAssertion) { $e } }
foreach ($e in $checkEs) {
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

# ── 以下两项是"环境类"检查，与业务断言无关。同一台机器、同样的构建配置下
#    它们基本不会变；每天跑一次足够。-Quick 跳过以省约 12s。
#    （原第三项「自测兜底还原」已随 T-288 删除，见下方注释。）

if (-not $Quick) {
    # T-288 步骤 3：原「自测兜底还原」（check-selftest-restore.py）已删除。
    # 它验证的是「自测改皮肤/尺寸 → 写 .selftest-backup → 被强杀后下次启动自动还原」，
    # 而皮肤、尺寸与备份/还原代码都随 PetModel 一起删除了。
    # 现在的自测**不改用户任何设置**（E1~E31 只读状态 + 增删自己的探针待办），
    # 所以「测试污染用户数据」这个风险本身消失了，不是漏测。
    Write-Host "── 环境检查（-Quick 可跳过）──────────────" -ForegroundColor Cyan
    # 不弹控制台（T-217）：exe 必须是 GUI 子系统。若有人把 CMakeLists 的 WIN32_EXECUTABLE
    # 删掉，用户双击就会看到黑窗——这条不靠记忆，每次自测自动判定。
    python (Join-Path $PSScriptRoot 'check-no-console.py')
    if ($LASTEXITCODE -ne 0) { throw "控制台窗口检测失败（见上方输出）：exe 可能退回了 CONSOLE 子系统，检查 CMakeLists 的 WIN32_EXECUTABLE" }

    # 单实例（T-220）：曾经 removeServer() 在 Windows 是空实现 + 管道无实例上限，
    # 导致第二个实例也能 listen 成功，桌面上出现两只宠物。这条只在改了相关代码时才可能坏，
    # 但它坏了的症状（自测偶发 E9 fired=0）极难定位，值得每次完整自测跑一遍。
    python (Join-Path $PSScriptRoot 'check-single-instance.py')
    if ($LASTEXITCODE -ne 0) { throw "单实例机制失效（见上方输出）：第二个实例没有自行退出" }
}
# 子窗口拖动已由进程内断言 E18 覆盖（注入假光标走真实 begin/moveStep/end 路径）。
# 这里不再做鼠标自动化：本机自动化会话投递不了鼠标拖拽（连记事本都拖不动），
# 那条路只会产生假 FAIL。E18 已在 -Quick 模式下照跑。

# 关联文档同步（铁律 17）：断言编号 / 目录树 / 文档地图链接必须一致。
# 放在 selftest 末尾而非单独命令，确保每次自测都顺带校验，不依赖记忆。
# 同时确保提交门禁已启用（铁律 18）：core.hooksPath 不在版本库里，clone/重装后会丢失。
$hooksPath = git config --get core.hooksPath
if ($hooksPath -ne 'tools/dev/hooks') {
    git config core.hooksPath tools/dev/hooks
    Write-Host "已启用提交门禁：core.hooksPath = tools/dev/hooks" -ForegroundColor Yellow
}
# 文档检查很便宜（合计 1s），-Quick 也不跳过：改了代码没同步文档是常见疏漏。
python (Join-Path $PSScriptRoot 'check-doc-sync.py') $root
if ($LASTEXITCODE -ne 0) { throw "关联文档失同步，见上方 check-doc-sync 输出" }

# UI 设计规范 R1~R8（D-44 / T-256）：静态扫描 QML，约 0.1s。
# 与文档检查同理——很便宜，-Quick 也跑。改 QML 不跑这条，界面会静默偏离规范
#（QML 是运行时加载，构建成功不代表合规）。
python (Join-Path $PSScriptRoot 'check-ui-spec.py') $root
if ($LASTEXITCODE -ne 0) { throw "UI 设计规范违规，见上方 check-ui-spec 输出" }

# 脚本可解析 + 可发现 + 拒绝未知参数（T-260 / T-265）：约 0.4s。
# 为什么自测也要跑：自测本身就是 .ps1，若某个脚本坏了，症状可能是"自测跑不起来"，
# 那时再排查会以为是产品问题。先证明工具箱自己是好的。
# T-265 追加两项：脚本有摘要（否则 sp.py list 里显示不出它能干什么）、
# 读参数的有守卫（否则未知参数被静默吞掉——一天踩过三次，D-48）。
python (Join-Path $PSScriptRoot 'check-scripts.py') --quiet
if ($LASTEXITCODE -ne 0) { throw "脚本检查未通过（语法/摘要/参数守卫），见上方 check-scripts 输出" }

# T-932/T-942：意图触发词覆盖门禁（每个触发词必须有用例，漏加即红）
python (Join-Path $PSScriptRoot 'check-intent-coverage.py')
if ($LASTEXITCODE -ne 0) { throw "意图触发词覆盖不足，见上方 check-intent-coverage 输出" }

# T-950/B1~B5：能力声明↔实现 对账门禁
python (Join-Path $PSScriptRoot 'check-capability-sync.py')
if ($LASTEXITCODE -ne 0) { throw "能力声明漂移，见上方 check-capability-sync 输出" }

# T-961/D-83：命令协议表↔代码 对账门禁
python (Join-Path $PSScriptRoot 'check-command-table.py')
if ($LASTEXITCODE -ne 0) { throw "命令协议表与代码不一致，见上方 check-command-table 输出" }

# T-965/D-84：操作指引三锚点↔代码 对账门禁
python (Join-Path $PSScriptRoot 'check-guide-anchors.py')
if ($LASTEXITCODE -ne 0) { throw "操作指引文件位置与代码不一致，见上方 check-guide-anchors 输出" }

# 用户可见文档（D-16）：功能介绍.html / 需求路线图.html 由数据源生成，数据源变了就必须重新生成。
# --check 只比对不写入，过期则报错并给出重新生成的命令。
python (Join-Path $PSScriptRoot 'gen-html-docs.py') --check
if ($LASTEXITCODE -ne 0) { throw "HTML 文档过期，执行：python tools/dev/gen-html-docs.py" }

if ($Quick) {
    $scope = if ($wantEs.Count -gt 0) { "E" + ($wantEs -join ",E") } else { "E1~E$MaxAssertion" }
    Write-Host "✅ 快速自测通过：$scope 全 PASS，退出码 0，文档同步、UI 规范、意图覆盖（已跳过环境检查，提交前请跑完整模式）" -ForegroundColor Green
} else {
    Write-Host "✅ 自测通过：E1~E$MaxAssertion 全 PASS，退出码 0，无控制台窗口，单实例有效，文档同步，UI 规范，HTML 文档最新，提交门禁启用" -ForegroundColor Green
}

# 自测通过标记（T-229）：提交门禁 [阶段 5] 要求"改了产品代码必须有自测证据"。
# 只有**完整模式**才写标记——-Quick 跳过环境检查，不足以作为提交依据
# （WORKFLOW §2.4 明确"-Quick 通过时会提示提交前请跑完整模式"）。
# 标记记录 HEAD 与时间，便于门禁判断它是否针对当前代码。
$stampDir = Join-Path $root 'build-ninja'
if (-not $Quick -and (Test-Path $stampDir)) {
    $stamp = Join-Path $stampDir '.selftest-passed'
    # T-238：标记里额外记录**慢检查**的结论。
    # 背景（用户 2026-12-11）："代码提交比较慢，提交前需要保证任务准确了，
    # 不需要在提交过程中再去校验问题，需要在校验前完成"。
    # 实测两项慢检合计约 12s（无控制台 6.3s + 单实例 5.6s），
    # 而它们在上面**刚刚跑过**。让 pre-commit 再跑一遍纯属重复劳动。
    # 现在改为：慢检结论写进标记，pre-commit 只读标记做秒级复核。
    # 关键点：标记含 HEAD，且门禁会比对——改了代码却没重跑自测，标记会失效。
    # 关键点（T-258 修正）：标记记录的是**产品代码内容指纹**，不是 HEAD。
    # 原实现只记 HEAD，并要求"标记 HEAD == 当前 HEAD"，但自测必然跑在提交**之前**，
    # 此时 HEAD 还是上一个提交——这条判据在正常流程里永不成立，于是门禁只好退让成
    # "HEAD 不同就宽限 12 小时"，实际退化为「12 小时内跑过一次自测」，
    # 与你要提交的代码毫无关系（**名字对、语义错**，与 D-43 同类）。
    # 内容指纹与提交时机、HEAD 先后完全无关：改一个字节就变，没改就相同。
    $digest = (python (Join-Path $PSScriptRoot 'check-gate.py') digest) 2>$null
    if (-not $digest) { $digest = 'unknown' }
    $stampLines = @(
        "完整自测通过  $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')  digest=$digest",
        "console=ok single=ok"
    )
    $stampLines | Set-Content $stamp -Encoding UTF8
    Write-Host "已写入自测通过标记（含内容指纹与环境检查结论）：$stamp（digest=$digest）" -ForegroundColor DarkGray
}
if (Test-Path $logFile) { Remove-Item $logFile -Force -Confirm:$false }
