# 一键同步代码到 GitHub（铁律 7 的执行点 —— **交付即推送，默认执行**，D-71）
# 用法：.\tools\dev\sync-github.ps1                     # 正常推送
#       .\tools\dev\sync-github.ps1 -DryRun             # 只跑门禁 + 看会推什么，不上传
#       .\tools\dev\sync-github.ps1 -SkipGate -SkipGateReason "门禁本身刚修好"
#       .\tools\dev\sync-github.ps1 -UseApi             # 网络回退：走 Git Data API
#
# ── T-291b（2026-12-15）：从「用户说推才推」改为「交付即推送」───────────
# D-38（2026-12-12）当时规定"默认不推"，理由是**每次推送要 4~5 分钟**
# （API 全量上传 190 个文件），一轮任务改几遍就是十几分钟纯等待。
# **那个理由已经不成立**：T-290/T-291 修完后 `git push` 实测 3.5~8 秒，
# 压测 10/10 全成功。用户的原话是「既然每次执行github推送这么快，
# 需要定在流程门禁内， 代码修改完就直接推送github」。
# 于是 D-71 取代 D-38：**合并到 main 后自动推送，不再等人开口**。
# 旧规则保留在 D-38 里作为历史记录，但**不再是当前约束**。
#
# ── T-291（2026-12-15）：推送方式从 API 改回 `git push` ──────────────────
# 旧版文档与脚本都说"本机 git 协议被阻断（github.com:443 不通），只能用 api.github.com"。
# 这个前提**今天已经不成立**，实测（同一台机器、同一时刻）：
#   · 直连 `git push --dry-run`    5.27s  ✅
#   · 走代理 `git push --dry-run`  6.26s  ✅
#   · 直连 `git ls-remote`         1.73s  ✅
#   · Git Data API 全量上传 215 文件  约 400s（串行、每文件一次 POST /git/blobs、单次往返 1.9s）
# 也就是 **git push 比 API 快约 70 倍**，而且它天然增量、天然携带真实历史。
#
# 所以现在：**默认 `git push`**，`-UseApi` 作为网络再次变差时的兜底。
# 兜底保留 API 路径不是摆设——2026-12-15 之前它确实是唯一能用的路。
#
# ── 为什么同步前必须跑门禁（D-20 教训）──
# pre-commit 钩子只在 `git commit` 时触发。本项目历史上日常不走 `git commit`（走 API 直传），
# 于是 commit 门禁（分层依赖 / 关联文档同步 / HTML 一致性 / 铁律 18 自身）
# 对**真实提交路径从未生效过**。D-20 那轮就是这样把一堆未同步的文档直接推上去的。
# 现在虽然回到了 `git push`，门禁仍在这里再跑一遍——因为 push 可能推的是**若干条早已
# commit 过、当时门禁还很弱**的提交（这次的 13 条就是），推送前复核一次是最后一道闸。
# T-261：`[CmdletBinding()]` 让**未声明的参数直接报错**。
# 原先没有它，`.\sync-github.ps1 -DryRun`（我自己诊断时手误写的）**不报错、静默忽略**，
# 然后照常执行完整流程——差一点就对着远端推了一次不该推的。
# 判据（与 D-46/D-47 同源）：**"我以为它没做"和"它真的没做"是两件事**。
#
# ⚠ 位置有讲究：`[CmdletBinding()]` 必须在 `param(...)` **之前**。
#   我第一次写在了 param 块之后，PowerShell 静默忽略它（不报错、不生效），
#   于是 `-DryRun` 照样被接受。**验证时看到"门禁跑完了"就以为生效了，
#   实际生效的证据应该是"未知参数被拒绝"**。
[CmdletBinding()]
param(
    # T-291：`-Message` 已废弃但**必须保留声明**，否则老命令（含文档里的示例、
    # 用户肌肉记忆）会因 [CmdletBinding()] 被判"未知参数"而直接报错。
    # 提交信息来自**本地 git 提交本身**（push 推的是已有 commit），
    # 传了它也不会被用上——所以下面显式警告，绝不允许"以为改了、其实没改"。
    [string]$Message = "",
    # T-259：-SkipGate 必须带理由（-SkipGateReason "..."），否则拒绝执行。
    # 用户 2026-12-13："不需要给我们开发中太多自定义的空间"。
    # 一个可以静默按下的开关等于没有门禁——按下它的成本是零，事后也查不到谁按的、为什么。
    [switch]$SkipGate,
    [string]$SkipGateReason = "",
    # T-291：只演练、不上传。为什么必须加它：
    # 我在验证参数守卫时直接跑了带 -SkipGate 的命令，结果它绕过门禁**一路走到真上传**，
    # 差一点就对着远端推了一次没人要求推的东西。
    # 教训与 T-261 同源——"想验证它拒绝坏参数"的手段本身，不该具备执行副作用的能力。
    [switch]$DryRun,
    # T-291：网络回退。git push 走不通时（代理 502 / 断流 / 443 被拦）
    # 改走 Git Data API（git_push_history.py，已修好增量）。
    [switch]$UseApi,
    # T-291：关掉"git push 失败后自动回退 API"的行为。
    # 默认**开着**——因为实测代理对 github.com 会 502、对 api.github.com 稳定，
    # 用户要的是"推上去"，不是"必须用某条路推"。
    # 需要看 git push 的真实失败（排查链路问题时）才加这个开关。
    [switch]$SkipApiFallback
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

# T-291b：`Set-Location` 改的是**整个 runspace 的当前位置**，不是本脚本的私有状态。
# 被 `branch.ps1` 用 `&` 调用时，本脚本跑完会把调用者的 cwd 悄悄留在仓库根——
# 症状极隐蔽：调用脚本后续步骤、以及用户在同一窗口的下一条命令，都在一个
# 没人要求过的目录里执行。**"改了别人的状态"和"没改"在输出上看不出区别。**
# 处置：进场先记住原始位置，所有退出路径统一走 Exit-Sync 恢复。
# （用 try/catch 兜住"原目录已不存在"——恢复失败不该盖住真正的推送结果。）
#
# 附带事实（实测，不要照传言写）：`&` 调用的 .ps1 里执行 `exit N`
# **只退出该脚本自身**，不会杀掉调用它的脚本；外层继续跑、`$LASTEXITCODE` 拿到 N。
# 所以这里保留 exit，只是为了顺带把 cwd 恢复掉。
$script:EntryLocation = (Get-Location).Path
function Exit-Sync([int]$Code) {
    if ($script:EntryLocation) {
        try { Set-Location -LiteralPath $script:EntryLocation -ErrorAction Stop } catch { }
    }
    exit $Code
}
Set-Location $root

# T-291：用了就明确告知"没生效"，而不是默默吞掉（D-46 同源判据：
# "我以为它生效了"和"它真的生效了"是两件事）。
if (-not [string]::IsNullOrWhiteSpace($Message)) {
    Write-Warning "-Message 已废弃，本次忽略：$Message"
    Write-Warning "  现在提交信息来自本地 git 提交（按 git log 逐条重建）。"
    Write-Warning "  想改推送说明，请先 git commit 一条带该信息的提交。"
}

# ── 同步前门禁（与 tools/dev/hooks/pre-commit 保持同一套检查）──
if (-not $SkipGate) {
    Write-Host "── 同步前门禁 ──────────────────────────────────"
    $gateFailed = @()

    # [1] 分层依赖规则（ARCHITECTURE.md 单向依赖）
    python tools/dev/check-deps.py 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "  ❌ 分层依赖违规（python tools/dev/check-deps.py 查看详情）"
        $gateFailed += "分层依赖"
    } else {
        Write-Host "  ✅ 分层依赖"
    }

    # [1b] 代码不变量（铁律 4/5/6，2026-12-14）。与 pre-commit 同一判据——
    #      两条提交路径（git commit / Git Data API 直传）必须查同一套规则，
    #      否则 D-20 那类"绕过门禁的暗道"会重新出现。
    python tools/dev/check-invariants.py . 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "  ❌ 违反代码不变量（铁律 4/5/6，python tools/dev/check-invariants.py 查看详情）"
        $gateFailed += "代码不变量"
    } else {
        Write-Host "  ✅ 代码不变量（注册表 HKCU / 无空 catch / QML 零逻辑）"
    }

    # [2] 关联文档同步（铁律 17）+ [5] 任务可追溯性（铁律 8）
    python tools/dev/check-doc-sync.py 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "  ❌ 关联文档失同步 / 任务不可追溯（python tools/dev/check-doc-sync.py 查看详情）"
        $gateFailed += "文档同步"
    } else {
        Write-Host "  ✅ 关联文档同步 + 任务可追溯"
    }

    # [2b] UI 设计规范 R1~R8（D-44 / T-256）
    # D-20 教训：门禁必须同时接入 git commit 钩子与 GitHub 同步脚本，
    # 否则日常走同步脚本时这条规则从未生效过。
    python tools/dev/check-ui-spec.py 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "  ❌ UI 设计规范违规（python tools/dev/check-ui-spec.py 查看详情）"
        $gateFailed += "UI 规范"
    } else {
        Write-Host "  ✅ UI 设计规范 R1~R8"
    }

    # [2b-2] 文案 key 化（D-112 / T-995）
    python tools/dev/check-text-id.py 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "  ❌ 文案 key 化违规（python tools/dev/check-text-id.py 查看详情）"
        $gateFailed += "文案 key 化"
    } else {
        Write-Host "  ✅ 文案 key 化（D-112）"
    }

    # [2c] 脚本可解析 + 可发现 + 拒绝未知参数（T-260 / T-265）
    # 这一项对本脚本自己尤其重要：它只在"用户说推 GitHub"时才被执行，
    # 一旦它自己语法坏了，症状是"推送直接失败"，而提交门禁全绿。
    python tools/dev/check-scripts.py --quiet 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "  ❌ 脚本检查未通过（语法/摘要/参数守卫，python tools/dev/check-scripts.py 查看详情）"
        $gateFailed += "脚本检查"
    } else {
        Write-Host "  ✅ 脚本可解析 + 可发现 + 拒绝未知参数"
    }

    # [4] 用户可见 HTML 文档与数据源一致（D-16）
    python tools/dev/gen-html-docs.py --check 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "  ❌ HTML 文档过期（python tools/dev/gen-html-docs.py 重新生成）"
        $gateFailed += "HTML 文档"
    } else {
        Write-Host "  ✅ HTML 文档最新"
    }

    # [5][7] 环境检查（D-89 按日摊销）：读 .envcheck-passed 秒级复核，不在推送过程实跑。
    # 当日 + 环境相关代码未变 → 复用；否则需先跑 selftest -Full 实跑环境检查。
    # 与 pre-commit 同源（check-gate env-status），两条提交路径查同一套规则（D-20）。
    if (Test-Path "build-ninja\bin\DeskMate.exe") {
        $envStatus = (python tools/dev/check-gate.py env-status 2>$null | Out-String).Trim()
        if ($envStatus -eq "valid") {
            Write-Host "  ✅ 无控制台 + 单实例有效（当日摊销标记，环境相关代码未变）"
        } else {
            Write-Host "  ❌ 环境检查标记缺失/跨日/环境相关代码已变（D-89）"
            Write-Host "     修复：.\tools\dev\selftest.ps1 -Full   # 实跑环境检查并写当日标记"
            $gateFailed += "环境检查"
        }
    } else {
        Write-Host "  ⏭  跳过环境检查（exe 未构建）"
    }

    if ($gateFailed.Count -gt 0) {
        Write-Host ""
        Write-Host "同步被拒绝：$($gateFailed -join '、') 未通过。"
        Write-Host "修复后重试。确属自举场景（如门禁脚本本身刚修好）才可用 -SkipGate。"
        Exit-Sync 1
    }
    # 门禁段结束时归零 `$LASTEXITCODE`。
    # 上面每条门禁都是 `python ... | Out-Null`，而 `$LASTEXITCODE` 是**全局**变量，
    # 它会留着"最后一个被调用的外部程序"的退出码。门禁全绿不等于那个值是 0——
    # 只要有一条门禁自身返回了非零、却被脚本判定为"可忽略"，它就会一路留到末尾。
    # **名字叫"最后退出码"，指的是最后一个外部程序，不是本脚本的成败。**
    # 显式归零，别让"别的程序的结果"冒充"本脚本的结果"。
    $global:LASTEXITCODE = 0
    Write-Host "──────────────────────────────────────────────"
} else {
    # T-259：豁免必须留痕。空理由直接拒绝，不接受"我先跳过之后再说"。
    if ([string]::IsNullOrWhiteSpace($SkipGateReason) -or $SkipGateReason.Length -lt 6) {
        # 注意：PowerShell 双引号字符串**不能用反斜杠转义**——`\"` 会把字符串提前结束，
        # 后面那个 `<` 就暴露成重定向操作符，整个脚本变成 ParseException（本轮踩过，
        # 症状是 "The '<' operator is reserved"，而且只有走到这个分支才报）。
        # 正确写法是反引号转义，或者干脆不用引号字符。
        Write-Host '❌ -SkipGate 必须同时给出 -SkipGateReason "至少 6 字的原因"。' -ForegroundColor Red
        Write-Host "   理由会打进日志，作为事后审计依据。"
        Write-Host "   用户 2026-12-13：「不需要给我们开发中太多自定义的空间」——"
        Write-Host "   可以静默按下的开关等于没有门禁。"
        Exit-Sync 1
    }
    Write-Warning "已跳过同步前门禁（-SkipGate）。理由：$SkipGateReason"
    Write-Host "   本次跳过已记录：$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')  $SkipGateReason" `
        -ForegroundColor DarkYellow
}

# ── T-292：推送前先确认「代理端口是活的」──────────────────────────────
# 2026-12-15 一天内本机代理端口变了两次（12298 → 5279 → 12900）。
# 端口变了而 $env:HTTPS_PROXY 没跟着变时，症状是：
#     CONNECT tunnel failed, response 502
#     OpenSSL SSL_read: unexpected eof
#     Failed to connect after 21094 ms
# **看起来像 GitHub 挂了，实际只是打在一个死端口上。**
# 这就是"反复修 GitHub 连接问题"的真正来源——每次都在修症状，没人确认端口。
#
# 所以：不信环境变量，**实测**找出当前活着的代理，再显式交给 git。
# 找不到就直接说清楚"没有可用代理"，而不是让 git 抛一个让人误判的 SSL 错误。
$proxyUrl = $env:HTTPS_PROXY
$proxyPort = $null
if ($proxyUrl -and $proxyUrl -match ':(\d+)\s*$') { $proxyPort = $matches[1] }
$probeScript = Join-Path $PSScriptRoot 'find-proxy.py'
if (Test-Path $probeScript) {
    $found = $null
    $savedP = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $out = & python $probeScript 2>$null | ForEach-Object { "$_".Trim() }
        if ($LASTEXITCODE -eq 0 -and $out) { $found = ($out | Select-Object -Last 1) }
    } finally {
        $ErrorActionPreference = $savedP
    }
    if ($found) {
        $foundPort = ($found -split ':')[-1]
        if ($proxyPort -ne $foundPort) {
            Write-Host "  ⚠ 代理端口已变：环境变量 $($proxyUrl) → 实际可用 $found" -ForegroundColor DarkYellow
            Write-Host "     （这是本机常态：代理重启会换端口。已自动改用活着那个。）" -ForegroundColor DarkYellow
        }
        # 只在本进程内改环境变量：git 会读它，且不影响用户其他终端
        $env:HTTPS_PROXY = "http://$found"
        $env:HTTP_PROXY = "http://$found"
        $env:https_proxy = "http://$found"
        $env:http_proxy = "http://$found"
        Write-Host "  代理：$found ✅"
    } else {
        Write-Host "  ⚠ 没探测到可用代理。若是直连环境可忽略；否则先启动代理再用 -UseApi。" -ForegroundColor DarkYellow
    }
}

# 令牌文件路径（T-294：只认新名）。
# T-287 改名时这里曾是"新名优先 + 回退旧名"双查，理由是旧名是用户本机
# 已存在的文件、硬切会让推送当场失败。T-294 已把旧文件内容复制到新名
# （sha256 一致）并删除旧文件，所以这里可以硬切。
$tokenFile = Join-Path $env:USERPROFILE '.workbuddy\deskmate-gh-token'
# T-1021：令牌只给 API 路径用（见下面注释："git push 用 credential.helper=store 里
# 已有的凭据，与 GH_TOKEN 无关"）。旧版在脚本开头无条件 throw，导致**默认 git push
# 路径也被一个它根本不用的文件卡住**——用户本机没有令牌文件时，明明 git push 可用
# 也推不了（本轮实测）。改成：文件存在就顺带读进来（给 API 回退用），缺失时只有
# 真要走 API 的场合才报错。
$token = $null
if (Test-Path $tokenFile) {
    $token = (Get-Content $tokenFile -Raw).Trim()
    if ($token) { $env:GH_TOKEN = $token }
}
if (-not $token) {
    if ($DryRun) {
        # -DryRun 只演练到"列出要推什么"为止，不需要真令牌。
        Write-Host "  [DryRun] 未找到令牌文件，但演练模式不需要令牌，继续。" -ForegroundColor DarkYellow
        $env:GH_TOKEN = "dry-run-placeholder"  # secret-allow B12: 演练占位符非真实令牌，DryRun不上传
    } elseif ($UseApi) {
        throw "使用 -UseApi 需要令牌文件（repo 权限）：`n  $tokenFile"
    } else {
        Write-Host "  ⚠ 未找到令牌文件（$tokenFile）：默认 git push 不受影响，但链路失败时无法自动回退 API。" -ForegroundColor DarkYellow
    }
}

# ── T-291：推送方式 ───────────────────────────────────────────────────
# 默认 `git push`；`-UseApi` 走 Git Data API（增量）。
#
# ⚠ **实话实说：两条路都不稳定，但失败模式不同**（2026-12-15 实测，同一小时）：
#   · `git push`（走代理 http://127.0.0.1:5279）
#       快时 4~6 秒；但代理对 github.com 极不稳定——
#       实测 8 次连续尝试 **0 次成功**，报 `CONNECT tunnel failed, response 502`；
#       单测 curl 代理对 github.com 三次：200(13.8s) / 200(20.0s) / 000(超时)；
#       另有 `OpenSSL SSL_read: unexpected eof`（21.9s）。
#   · `git push` 绕过代理直连
#       `Failed to connect to github.com:443 after 21094 ms` —— 直连不通。
#   · `api.github.com` 走同一个代理
#       0.47s 稳定 200。**同一时刻、同一代理，两个域名的可用性完全不同。**
#   · Git Data API 增量上传
#       稳定成功（本次推 2 条提交，数秒完成）。慢的是**全量**那条路（215 文件约 400s），
#       而增量只需推本地新增的几条。
#
# 所以：**默认 git push 是正确的选择——它快一个数量级，但它依赖的 github.com 链路
# 本机确实不稳**。失败时不要重试超过 2 次（代理 502 是链路层问题，重试无用），
# 直接转 `-UseApi`。这就是 `-UseApi` 存在的意义，不是摆设。
#
# 令牌只给 API 路径用（git push 用 credential.helper=store 里已有的凭据，
# 与 GH_TOKEN 无关）。所以 API 令牌缺失时不再影响默认路径——旧版是硬失败。

$beforeSha = (git rev-parse HEAD 2>$null)
if ($LASTEXITCODE -ne 0) { throw "无法读取本地 HEAD（不是 git 仓库？）" }

if ($UseApi) {
    # ── API 路径（增量，T-290 修好指纹判断）──
    if (-not $token) {
        throw "使用 -UseApi 需要令牌文件（repo 权限）：`n  $tokenFile"
    }
    $env:GH_TOKEN = $token
    Write-Host "── 推送方式：Git Data API（增量）─────────────────" -ForegroundColor Cyan
    $syncArgs = @((Join-Path $PSScriptRoot 'git_push_history.py'), '.', '-b', 'main')
    if ($DryRun) { $syncArgs += '--dry-run' }
    # 与 Invoke-Git 同一个坑：python 的 traceback 也走 stderr，
    # 在 $ErrorActionPreference='Stop' 下会被当成致命错误抛出，
    # 于是"脚本自己打印了清晰的错误原因"变成一个 PowerShell 异常外壳，
    # 真实报错被埋掉（本轮实际踩到：只看到 NativeCommandError，看不到 traceback 正文）。
    $saved = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $apiOut = & python @syncArgs 2>&1 | ForEach-Object { "$_" }
        $syncExit = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $saved
    }
    $apiOut | ForEach-Object { Write-Host $_ }
    if ($DryRun) {
        Write-Host "  [DryRun] 流程演练结束（退出码 $syncExit，不做成败判定）。" -ForegroundColor DarkYellow
        $global:LASTEXITCODE = 0
        Exit-Sync 0
    }
    if ($syncExit -eq 3) {
        # 退出码 3 = 历史完全分叉，增量脚本拒绝覆盖（它不替用户做破坏性决定）。
        Write-Host ""
        Write-Host "❌ 远端与本地没有任何一条提交内容相同，历史完全分叉。" -ForegroundColor Red
        Write-Host "   这是破坏性操作，脚本不会替你做决定。确认要用本地历史覆盖远端时，手工执行："
        Write-Host "     `$env:GH_TOKEN = (Get-Content `$env:USERPROFILE\.workbuddy\deskmate-gh-token -Raw).Trim()"
        Write-Host "     python tools\dev\git_push_history.py . --allow-force"
        throw "同步被拒绝（历史分叉，需人工确认）"
    }
    if ($syncExit -ne 0) { throw "同步失败（退出码 $syncExit）" }
} else {
    # ── 默认路径：git push ──
    Write-Host "── 推送方式：git push ────────────────────────────" -ForegroundColor Cyan

    # 先看清要推什么，免得"推完了才发现推错分支/推了不该推的"
    $branch = (git rev-parse --abbrev-ref HEAD).Trim()
    if ($branch -ne 'main') {
        Write-Warning "当前在分支 '$branch'，不是 main。推的是 $branch → origin/$branch"
    }

    # 增量清单（只读，零副作用）
    $pending = @(git rev-list --count "origin/$branch..HEAD" 2>$null)
    if ($LASTEXITCODE -eq 0 -and $pending.Count -gt 0) {
        Write-Host "  待推 $($pending[0]) 条提交 → origin/$branch"
    }

    # ── git 调用的统一包装 ──────────────────────────────────────────────
    # PowerShell 5.1 在 `$ErrorActionPreference='Stop'` 下，**原生命令往 stderr 写一行
    # 也算致命错误**（NativeCommandError）。而 git 恰恰把正常进度（"To https://..."、
    # "remote: Resolving deltas..."）写在 stderr——于是"推送成功"会被判定为"脚本崩溃"。
    #
    # 这个坑本轮实测踩到两次：`2>&1 | Out-String` 也不行，因为管道建成之前错误就抛了。
    # 唯一可靠做法：**在调用期间临时把错误策略放宽**，调用完立刻恢复，
    # 然后用 `$LASTEXITCODE`（原生命令的唯一真实判据）决定成败。
    # 不能用 try/finally 之外的写法——恢复必须无条件执行，否则后面的门禁全部静默失效。
    function Invoke-Git {
        param([Parameter(ValueFromRemainingArguments = $true)][string[]]$GitArgs)
        $saved = $ErrorActionPreference
        $ErrorActionPreference = 'Continue'
        try {
            $out = & git @GitArgs 2>&1 | ForEach-Object { "$_" }
            return @{ ExitCode = $LASTEXITCODE; Output = ($out -join "`n") }
        } finally {
            $ErrorActionPreference = $saved
        }
    }

    if ($DryRun) {
        # --dry-run 真的不发数据包，只做握手与 ref 比较。
        $r = Invoke-Git push --dry-run origin "HEAD:refs/heads/$branch"
        Write-Host $r.Output.Trim()
        Write-Host "  [DryRun] git push 演练结束（退出码 $($r.ExitCode)，未上传任何数据）。" -ForegroundColor DarkYellow
        $global:LASTEXITCODE = 0
        Exit-Sync 0
    }

    # 计时：日志里留下真实耗时，下次判断"变慢了"时有基线可对
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $r = Invoke-Git push origin "HEAD:refs/heads/$branch"
    $pushExit = $r.ExitCode
    $sw.Stop()
    Write-Host $r.Output.Trim()
    Write-Host ("  耗时 {0:N1}s" -f $sw.Elapsed.TotalSeconds)

    if ($pushExit -ne 0) {
        # ── 自动回退到 API（T-291 实测：代理对 github.com 会 502，对 api.github.com 稳定）──
        # 判据是**报错文本**而不是"重试几次"：CONNECT tunnel failed / 502 / SSL_read /
        # schannel / timed out / Could not connect 都是链路层问题，重试 100 次也一样。
        # 「网络不可达」和「推送被拒（non-fast-forward）」是两件事，必须分开处理——
        # 后者要人看历史，前者换条路就行。
        $linkErr = $r.Output -match '(CONNECT tunnel failed|response 502|SSL_read|schannel|timed out|Could not connect|Failed to connect|connection reset)'
        $rejected = $r.Output -match '(non-fast-forward|\[rejected\]|fetch first)'
        Write-Host ""
        if ($rejected) {
            Write-Host "❌ 推送被拒：远端有你本地没有的提交（non-fast-forward）。" -ForegroundColor Red
            Write-Host "   这不是网络问题，是历史不一致。两种成因，先分清再动手："
            Write-Host ""
            # 成因一（本机高发）：远端是 API 重建出来的"影子历史"——
            # 内容与本地完全一致、只是 SHA 不同（GitHub 剥掉提交信息末尾换行，见 T-290）。
            # 判据：远端独有与本地独有的提交**tree 逐个相同**。
            $remoteOnly = @(git log --format='%T' "HEAD..origin/$branch" 2>$null)
            $localOnly = @(git log --format='%T' "origin/$branch..HEAD" 2>$null)
            $sameTrees = ($remoteOnly.Count -eq $localOnly.Count) -and
                         (@(Compare-Object $remoteOnly $localOnly -SyncWindow 0).Count -eq 0)
            if ($remoteOnly.Count -gt 0 -and $sameTrees) {
                # ── T-990 根治：影子历史自动对齐，不再只打印命令等人工 ──
                # 旧版到这里只打印 force-with-lease 命令然后 throw，于是每次 API 推完
                # 下次 git push 必报 non-fast-forward、必需人工补推——这就是"反复推送失败"
                # 的第三个根因。现在：tree 逐个相同已证明内容一致（零数据丢失风险），
                # 直接 force-with-lease 把远端 SHA 对齐到本地，一次调用即成。
                # force-with-lease 带远端当前 SHA 作护栏：若远端在我们读取后又变了，
                # 它会拒绝而不是盲覆盖——比 --force 安全。
                Write-Host "   成因：远端是 API 重建的「影子历史」——" -ForegroundColor Yellow
                Write-Host "         $($localOnly.Count) 条提交 tree 逐个相同，内容一致，只是 SHA 不同。" -ForegroundColor Yellow
                Write-Host "   T-990：内容已证一致，自动 force-with-lease 对齐远端 SHA（零数据丢失）。" -ForegroundColor Cyan
                $remoteSha = (git rev-parse "origin/$branch").Trim()
                $align = Invoke-Git push --force-with-lease="${branch}:$remoteSha" origin "HEAD:refs/heads/$branch"
                Write-Host $align.Output.Trim()
                if ($align.ExitCode -eq 0) {
                    Write-Host "✅ 影子历史已对齐，远端 SHA 与本地一致。" -ForegroundColor Green
                    $global:LASTEXITCODE = 0
                    Exit-Sync 0
                }
                Write-Host "⚠ 自动对齐失败（远端可能又变了），回退 API 路径。" -ForegroundColor DarkYellow
                # T-990：对齐失败显式走 API 回退（不能掉到末尾 throw——
                # non-fast-forward 不匹配 $linkErr，下面的链路回退分支不会接住它）。
                if (-not $SkipApiFallback -and $token) {
                    $env:GH_TOKEN = $token
                    $fbArgs = @((Join-Path $PSScriptRoot 'git_push_history.py'), '.', '-b', $branch)
                    $savedA = $ErrorActionPreference
                    $ErrorActionPreference = 'Continue'
                    try {
                        $fbOutA = & python @fbArgs 2>&1 | ForEach-Object { "$_" }
                        $fbExitA = $LASTEXITCODE
                    } finally {
                        $ErrorActionPreference = $savedA
                    }
                    $fbOutA | ForEach-Object { Write-Host $_ }
                    if ($fbExitA -eq 0) {
                        Write-Host "✅ 已通过 API 回退推送完成。" -ForegroundColor Green
                        $global:LASTEXITCODE = 0
                        Exit-Sync 0
                    }
                }
                throw "影子历史对齐与 API 回退均失败"
            } else {
                Write-Host "   成因：两边历史真的分叉了（有对方没有的提交）。先看差异："
                Write-Host "     git log --oneline HEAD..origin/$branch    # 远端独有"
                Write-Host "     git log --oneline origin/$branch..HEAD    # 本地独有"
                Write-Host "   确认要合并就 merge/rebase；确认要用本地覆盖远端才 force。"
                throw "推送被拒（历史真分叉，需人工确认）"
            }
        }
        if ($linkErr -and -not $SkipApiFallback) {
            Write-Host "⚠ git push 链路失败（代理对 github.com 不稳，实测 502 / SSL_read / 连不上）。" -ForegroundColor DarkYellow
            Write-Host "  自动回退到 Git Data API（增量）：同代理下 api.github.com 实测稳定（0.47s）。" -ForegroundColor DarkYellow
            Write-Host ""
            if (-not $token) {
                throw "回退需要令牌文件（repo 权限），但未找到：`n  $tokenFile"
            }
            $env:GH_TOKEN = $token
            $fbArgs = @((Join-Path $PSScriptRoot 'git_push_history.py'), '.', '-b', $branch)
            $saved2 = $ErrorActionPreference
            $ErrorActionPreference = 'Continue'
            try {
                $fbOut = & python @fbArgs 2>&1 | ForEach-Object { "$_" }
                $fbExit = $LASTEXITCODE
            } finally {
                $ErrorActionPreference = $saved2
            }
            $fbOut | ForEach-Object { Write-Host $_ }
            if ($fbExit -eq 3) {
                Write-Host "❌ 远端与本地历史完全分叉，API 路径拒绝覆盖（需人工确认）。" -ForegroundColor Red
                throw "同步被拒绝（历史分叉）"
            }
            if ($fbExit -ne 0) { throw "API 回退也失败（退出码 $fbExit）" }
            Write-Host ""
            Write-Host "✅ 已通过 API 回退推送完成。⚠ 注意：API 重建的提交 SHA 与本地不同" -ForegroundColor Yellow
            Write-Host "   （GitHub 剥掉提交信息末尾换行，见 T-290），内容一致但下次 git push 会报" -ForegroundColor Yellow
            Write-Host "   non-fast-forward。届时二选一：git push --force-with-lease 对齐，或继续用 -UseApi。" -ForegroundColor Yellow
            $global:LASTEXITCODE = 0
            Exit-Sync 0
        }
        Write-Host "❌ git push 失败（退出码 $pushExit）。" -ForegroundColor Red
        throw "推送失败"
    }
    Write-Host "✅ 已推送到 origin/$branch" -ForegroundColor Green
}

# ── T-272：为什么"输出全绿、任务却标 failed"（2026-12-14 排查结论）──────────
#
# 先说结论：**这是本机环境对"后台任务启动过 GUI 子系统进程"的判定，不是脚本缺陷。**
# 脚本本身是好的；`exit 0` 也确实被执行了。**没有任何脚本改动能让它在带门禁时变成
# completed**——唯一能让它 completed 的办法是不启动 `DeskMate.exe`，而那正是门禁要做的事。
#
# 证据链（每条都是可复现的对照实验，不是推测）：
#   ① 后台 `exit 0` → completed；后台 `exit 1` → failed。
#      → "failed" 确实由退出码决定，不是纯外壳误标。
#   ② 本脚本末尾本来就有 `exit 0`（T-262 加的），带门禁时仍 failed。
#   ③ 逐项排除，单独测都正常：参数含空格/中文/括弧（加不加引号 argv 相同）、
#      `-Message` param 路径、`python … | Out-Null` 管道形态、后台无 TTY、
#      把 `$LASTEXITCODE` 归零、用 Start-Job 隔离 runspace。
#   ④ **A/B 单变量对照（决定性）**：两个探针脚本其余完全相同（都 `exit 0`、
#      都不改 `$LASTEXITCODE`、都后台跑）——
#        A 组启动一次 `DeskMate.exe` → **failed**
#        B 组不启动任何 exe       → **completed**
#      A 组的标准输出完整打印了"=== exit 0 ==="，即 `exit 0` 确实执行了。
#
# 所以根因是：**调用侧对"进程树里出现过 GUI 子系统进程"的任务判 failed**，
# 与脚本退出码无关。这同时解释了自测那次"STEP1~5 + E1~E23 全 PASS 却被标 failed"
# （`selftest.ps1` 同样启动 DeskMate.exe）——**同一个根因，不是两个 bug**。
#
# 已经排除的错误假设（写下来，免得下次重走）：
#   ✗ `$LASTEXITCODE` 残留门禁退出码 → 门禁段末尾归零后仍 failed；
#   ✗ 消息里的中文/括弧被拆参数 → 纯 ASCII 消息同样 failed；
#   ✗ `Start-Job` 隔离就能救 → 同样 failed（GUI 仍跑在同一桌面）。
#
# 因此本脚本**不试图"修好"这个 failed 标记**——它修不了，且改代码去迎合一个
# 环境判定只会掩盖真实问题。唯一可靠的验收判据是查 GitHub API（D-35）：
#   ✅ 任务标失败 ≠ 推送失败；以远端 main 的 SHA 为准。
#
# 保留的两处改动（都是"让语义显式"的无害改进，不是"修复"）：
#   1. 门禁段结束时归零 `$LASTEXITCODE`——名字叫"最后退出码"，它指**最后一个外部
#      程序**的结果，不是本脚本的成败，别让它冒充。
#   2. `exit 0` 保留：成功不该是"没有报错"的副产品（T-262）。
#
# 下面这行 diag 落盘用来确认"脚本确实走到了末尾"。带门禁时它会落盘、任务仍 failed，
# 这恰好第二次证明根因在调用侧。**下次再遇到"全绿却 failed"，先看这个文件在不在。**
$diag = Join-Path $PSScriptRoot "..\..\build-ninja\sync-exit.diag"
$diagMsg = "reached-exit0  $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')  Message.len=$($Message.Length) SkipGate=$SkipGate  LASTEXITCODE=$LASTEXITCODE"
try { Set-Content -Path $diag -Value $diagMsg -Encoding utf8 -ErrorAction SilentlyContinue } catch { }
Write-Host "  [diag] $diagMsg"
Write-Host "  [提示] 若本任务被标 failed 而上面已打印「已同步到 main」，属本机环境对"
Write-Host "         GUI 子进程任务的判定（T-272，见脚本尾部注释），请以 GitHub API 为准。"

$global:LASTEXITCODE = 0
Exit-Sync 0
