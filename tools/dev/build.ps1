# 构建：设置 MSVC 环境变量 + CMake 构建（无需 vcvars，适用于沙箱环境）
# 用法：.\tools\dev\build.ps1 [-Config Release|Debug] [-Target DeskMate]
[CmdletBinding()]
# 位置有讲究：[CmdletBinding()] 必须在 param(...) 之前。写在之后时
# PowerShell 静默忽略它（不报错、不生效），未声明的参数照样被丢弃。
# 证据不是"门禁跑完了"，而是"未知参数被拒绝"（T-261 / D-48）。
param(
    [ValidateSet('Release','Debug')][string]$Config = 'Release',
    [string]$Target = 'DeskMate',
    # 清理改名前的旧目标残留。默认**不做**（只警告）：删除是破坏性动作，
    # 而"哪些文件属于已消失的目标"没有 100% 可靠的本地判据，猜错会删掉活跃目录。
    # 详见下方旧目标残留段的注释（T-291）。
    [switch]$CleanStale
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root

$msvc = 'D:\product\VC\Tools\MSVC\14.29.30133'
$sdk = 'D:\Windows Kits\10'
$sdkVer = '10.0.22621.0'
$qt = 'F:\Qt\5.15.2\msvc2019_64'
$buildDir = if ($Config -eq 'Debug') { 'build-debug' } else { 'build-ninja' }

foreach ($p in @($msvc, $sdk, $qt)) {
    if (-not (Test-Path $p)) { throw "路径不存在：$p（请按本机环境修改脚本顶部变量）" }
}

$env:INCLUDE = "$msvc\include;$sdk\Include\$sdkVer\ucrt;$sdk\Include\$sdkVer\um;$sdk\Include\$sdkVer\shared;$sdk\Include\$sdkVer\winrt"
$env:LIB = "$msvc\lib\x64;$sdk\Lib\$sdkVer\ucrt\x64;$sdk\Lib\$sdkVer\um\x64"
$env:Path = "$msvc\bin\Hostx64\x64;$sdk\bin\$sdkVer\x64;$env:Path"

# 何时需要（重新）配置：
#   - 构建目录不存在；或
#   - 目录在、但 CMakeFiles/rules.ninja 缺失 —— 说明中间产物被清理过
#     （T-239 实测：只删 build-ninja/CMakeFiles 以释放空间后，ninja 报
#      "loading 'CMakeFiles\rules.ninja': 系统找不到指定的路径" 直接失败）。
#     原脚本只在"目录不存在"时配置，于是"清缓存"这个正常操作会把构建搞坏，
#     必须人工删整个目录才能恢复。这里改成按"配置状态是否完整"判断。
$needConfigure = (-not (Test-Path $buildDir)) -or
                 (-not (Test-Path (Join-Path $buildDir 'CMakeFiles/rules.ninja')))

# ── 旧目标清理（T-291）──────────────────────────────────────────────────
#
# **CMake 不会清理改名前的旧目标**。T-287 把 `SpiritPet` 改名为 `DeskMate` 后，
# 重新配置只是**新增** DeskMate 的规则，旧目标的一切原样留在原地：
#     build-ninja/bin/SpiritPet.exe(.manifest)
#     build-ninja/CMakeFiles/SpiritPet.dir/
#     build-ninja/SpiritPet_autogen/ + CMakeFiles/SpiritPet_autogen.dir/
# 实测（2026-12-15）：在已经重新配置成 DeskMate 的 build-debug 里跑完一次完整
# 构建，`bin/` 下 SpiritPet.exe / .ilk / .pdb 仍然在，一个字节都没被碰。
#
# 为什么这比"占点磁盘"严重：
#   ① 谁要是双击 `build-ninja\bin\SpiritPet.exe`，跑的是**十二月十日的旧程序**，
#      而且它看起来完全正常——界面、托盘、对话都在，只是少了此后所有修复。
#      这种"旧程序冒充新程序"没有任何报错能提示你。
#   ② 三个构建目录里同一份旧 exe 各有一份，谁新谁旧需要逐个看时间戳才知道。
#
# 判据用 **CMakeCache.txt 里的 CMAKE_PROJECT_NAME**：它是"这个目录当初给谁配置的"
# 唯一可信来源。和当前 CMakeLists.txt 的 project() 名不一致 → 整个目录是遗物，直接重建。
#
# 这里刻意写成"整个目录重建"而不是"逐项挑出旧文件删"：
# 第二版曾经尝试按名字挑（`<名字>.dir` / `<名字>_autogen`），两处都翻过车，记录下来：
#   ① 拿 **项目名** 当目标名去匹配 → 把 `DeskMate_autogen`（当前活跃目录）误判成残留删掉，
#      每次构建都白删一次自动 moc 目录，触发全量重编译；
#   ② 改用 `add_executable` 列表后，正则 `[A-Za-z0-9_]+` **不认连字符**，
#      `add_executable(mock-progress …)` 被截成 `mock`，于是 `mock-progress_autogen` 又被误判。
# 教训：**"从构建配置反推哪些文件是垃圾"这件事，判据本身就是猜的**。猜错的代价是删掉
# 活跃目录（后果是慢，但更难察觉的是——它每次构建都悄悄全量重编，没人知道为什么变慢了）。
# 所以这里只保留一个**确定能判准**的动作（项目名变了 → 整个目录重建），
# 其余残留一律交给下面的 `-CleanStale` 显式开关处理。
$currentProject = $null
$projLine = Select-String -Path (Join-Path $root 'CMakeLists.txt') -Pattern '^\s*project\s*\(\s*([A-Za-z0-9_.\-]+)' |
            Select-Object -First 1
if ($projLine -and $projLine.Matches.Count -gt 0) { $currentProject = $projLine.Matches[0].Groups[1].Value }

$cacheFile = Join-Path $buildDir 'CMakeCache.txt'
if ($currentProject -and (Test-Path $cacheFile)) {
    $cachedProject = $null
    $cLine = Select-String -Path $cacheFile -Pattern '^CMAKE_PROJECT_NAME:STATIC=(.+)$' | Select-Object -First 1
    if ($cLine) { $cachedProject = $cLine.Matches[0].Groups[1].Value.Trim() }

    if ($cachedProject -and $cachedProject -ne $currentProject) {
        Write-Host "⚠ 构建目录是旧项目配置：$buildDir 里记的是 '$cachedProject'，当前项目是 '$currentProject'" -ForegroundColor Yellow
        Write-Host "  整目录重建（改名前的产物如 $cachedProject.exe 会一并清掉）" -ForegroundColor Yellow
        Remove-Item -Recurse -Force $buildDir
        $needConfigure = $true
    }
}

# ── 旧目标残留：默认只警告，清理需 -CleanStale（T-291）────────────────────
#
# 正常目录里仍可能留着改名前的旧目标，CMake 永远不会清理它们。默认**只报告不删**：
# 删除是破坏性动作，而"哪些文件属于已消失的目标"这个判断没有 100% 可靠的本地依据。
# 报告的作用是让残留可见（否则只能靠人想起去翻目录），清理交给 `-CleanStale`。
if ((-not $needConfigure) -and (Test-Path $buildDir)) {
    $declaredTargets = @()
    # T-947：分层静态库后目标不止 add_executable——add_library 的 dm_* 也是
    # 当前声明的活跃目标，漏认会把它们误报成「旧目标残留」。
    $exeLines = Select-String -Path (Join-Path $root 'CMakeLists.txt') -Pattern '^\s*add_(?:executable|library)\s*\(\s*([A-Za-z0-9_.\-]+)'
    if ($exeLines) { $declaredTargets = @($exeLines | ForEach-Object { $_.Matches[0].Groups[1].Value }) }
    $knownNames = @($declaredTargets) + @($currentProject)

    if ($knownNames.Count -gt 0) {
        # 第一步：先扫描出**所有**"名字不在当前声明里"的候选旧目标名，一次性收集完。
        #
        # 为什么必须先收集再删：曾经写成"边判断边删"，于是删掉 `CMakeFiles\SpiritPet.dir`
        # 之后，顶层 `SpiritPet_autogen` 的伴生判据（要它存在才认）当场失效，
        # 那一轮就漏了，得再跑一次才清掉——**清理不幂等**。实测踩过两次。
        $candidateNames = New-Object System.Collections.Generic.HashSet[string]

        # ① CMakeFiles 下的 `<名字>.dir` / `<名字>_autogen.dir`。这是最可靠的来源：
        #    当前每个目标都在 add_executable 里逐个列了，凡是没列到的名字必然是旧目标。
        $cmakeFilesDir = Join-Path $buildDir 'CMakeFiles'
        if (Test-Path $cmakeFilesDir) {
            foreach ($d in Get-ChildItem -Path $cmakeFilesDir -Directory -ErrorAction SilentlyContinue) {
                $nm = $d.Name -replace '\.dir$', '' -replace '_autogen$', ''
                if ($nm -eq $d.Name) { continue }                       # 不是 <名字>.dir 形态
                if ($knownNames -contains $nm) { continue }
                [void]$candidateNames.Add($nm)
            }
        }
        # ② 顶层 `<名字>_autogen` 目录本身。必须单独扫：
        #    上一轮清理会把 `CMakeFiles\SpiritPet.dir` 一起删掉，于是"从 .dir 反推名字"这条路
        #    就再也看不到 SpiritPet 了，而顶层的 `SpiritPet_autogen` 还留在那里——
        #    实测正是这样漏了第三次。**候选名必须从所有可能的位置各扫一遍。**
        foreach ($d in Get-ChildItem -Path $buildDir -Directory -Filter '*_autogen' -ErrorAction SilentlyContinue) {
            $nm = $d.Name -replace '_autogen$', ''
            if ($knownNames -contains $nm) { continue }
            [void]$candidateNames.Add($nm)
        }
        # ③ bin 下的产物带出的名字（覆盖 .dir 已被清掉、只剩 exe 的情况）
        $binDir = Join-Path $buildDir 'bin'
        if (Test-Path $binDir) {
            foreach ($f in Get-ChildItem -Path $binDir -File -ErrorAction SilentlyContinue) {
                $base = $f.Name -replace '\.exe\.manifest$', '' -replace '\.(exe|ilk|pdb)$', ''
                if ($base -eq $f.Name) { continue }
                if ($knownNames -contains $base) { continue }
                [void]$candidateNames.Add($base)
            }
        }

        # 第二步：按名字**整体**收集待删项（同名的一切都属于它：exe/manifest/ilk/pdb/.dir/_autogen）
        $stale = @()
        foreach ($nm in $candidateNames) {
            foreach ($f in Get-ChildItem -Path $binDir -File -Filter "$nm.*" -ErrorAction SilentlyContinue) {
                $stale += $f
            }
            foreach ($p in @("CMakeFiles\$nm.dir", "CMakeFiles\$nm`_autogen.dir", "$nm`_autogen")) {
                $full = Join-Path $buildDir $p
                if (Test-Path $full) { $stale += Get-Item $full }
            }
        }

        if ($stale.Count -gt 0) {
            if ($CleanStale) {
                Write-Host "清理旧目标残留（-CleanStale，$($stale.Count) 项）：" -ForegroundColor DarkGray
                foreach ($a in $stale) {
                    try {
                        Remove-Item -Recurse -Force $a.FullName -ErrorAction Stop
                        Write-Host ("  - " + $a.FullName.Substring($root.Length + 1)) -ForegroundColor DarkGray
                    }
                    catch {
                        Write-Host ("  ! 删除失败（可能被占用）：" + $a.Name + " —— " + $_.Exception.Message) -ForegroundColor Yellow
                    }
                }
            }
            else {
                Write-Host "⚠ $buildDir 里有 $($stale.Count) 项旧目标残留（改名前的产物，CMake 不会自动清理）：" -ForegroundColor Yellow
                foreach ($a in $stale) { Write-Host ("  - " + $a.Name) -ForegroundColor Yellow }
                Write-Host "  它们不参与本次构建，但**双击其中任何一个 exe 跑的都是旧程序**。" -ForegroundColor Yellow
                Write-Host "  清理：.\tools\dev\build.ps1 -CleanStale" -ForegroundColor Yellow
            }
        }
    }
}

if ($needConfigure) {
    $ninja = 'F:\Qt\Tools\Ninja\ninja.exe'
    # ⚠ T-295 修：这里原本是
    #     $extra = if ($Config -eq 'Debug') { '-DCMAKE_BUILD_TYPE=Debug' } else { '' }
    # Release 时**不传 CMAKE_BUILD_TYPE**。这在 CMake 里不等于"默认 Release"——
    # 单配置生成器（Ninja）会沿用缓存里的值，而本仓库 `build-ninja/CMakeCache.txt`
    # 里恰好是 `CMAKE_BUILD_TYPE=Debug`（历史遗留）。结果是：
    #   `build.ps1 -Config Release` 产出的 exe **一直是 Debug 版**
    #   （链接 MSVCP140D.dll / VCRUNTIME140D.dll / ucrtbased.dll）。
    #
    # 而且这个 bug 长期不可见：Debug exe 单独跑没问题，自测也全绿。
    # 它只在 `build-installer.ps1` 里炸——那边用 `windeployqt --release`
    # 部署的是 **Release 版 Qt 库**，于是"Debug exe + Release 插件"混合，
    # 启动时报 `plugin cannot be loaded for module "QtQuick":
    # 插件…使用了不兼容的Qt库。(不能混合使用库的调试版本和发布版本。)`
    # 然后 main.cpp 因 QML 加载失败 `return -1`，进程秒退、无控制台输出。
    #
    # 修法：**永远显式传** CMAKE_BUILD_TYPE，不依赖缓存。
    # 判据不是"我传了参数"，而是"缓存里的值等于我传的值"——见下面的一致性检查。
    Write-Host "（重新）配置 CMake：$buildDir（$Config）" -ForegroundColor DarkGray
    cmake -S . -B $buildDir -G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" "-DCMAKE_PREFIX_PATH=$qt" "-DCMAKE_BUILD_TYPE=$Config"
    if ($LASTEXITCODE -ne 0) { throw "CMake 配置失败" }
}

# ── 构建类型一致性检查（T-295）──────────────────────────────────────────
#
# 光修上面那行还不够：`$needConfigure` 为假时（目录已存在且 rules.ninja 在）
# **根本不会重新配置**，缓存里的旧 Debug 会一直生效，改成 -Config Release 也没用。
# 所以每次构建前都比对一次"缓存里是什么 vs 我要什么"，不一致就重配。
#
# 为什么用 CMAKE_BUILD_TYPE 而不是看产物里的 CRT：后者要解析 PE 导入表，
# 而缓存值是 CMake 自己写的、唯一可信来源。
if (Test-Path (Join-Path $buildDir 'CMakeCache.txt')) {
    $btLine = Select-String -Path (Join-Path $buildDir 'CMakeCache.txt') `
                             -Pattern '^CMAKE_BUILD_TYPE:STRING=(.*)$' | Select-Object -First 1
    $cachedBT = if ($btLine) { $btLine.Matches[0].Groups[1].Value.Trim() } else { '' }
    if ($cachedBT -ne $Config) {
        Write-Host "⚠ $buildDir 的构建类型是 '$cachedBT'，本次要 '$Config' —— 重新配置" -ForegroundColor Yellow
        cmake -S . -B $buildDir -G Ninja "-DCMAKE_MAKE_PROGRAM=F:\Qt\Tools\Ninja\ninja.exe" `
              "-DCMAKE_PREFIX_PATH=$qt" "-DCMAKE_BUILD_TYPE=$Config" | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "CMake 重新配置失败（构建类型 $cachedBT -> $Config）" }
    }
}

# T-1023（D-133）：构建失败时必须把 cmake/ninja 的**真实错误**显示出来。
# 早先这里只写 `cmake --build ...; if ($LASTEXITCODE -ne 0) { throw "构建失败（$Config / $Target）" }`，
# 错误文本被吞掉（T-1022 实测：deskmate-selftest 编译报 C3861 看不到，只能手动拼环境变量重跑）。
# 做法：临时把 ErrorActionPreference 降为 Continue（PS5.1 会把原生程序 stderr 当 NativeCommandError），
# 用 Tee-Object 把输出同时打到屏幕并存下来，失败时把最后 30 行再汇总一遍。
$prevEap = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
$buildOut = $null
& cmake --build $buildDir --target $Target 2>&1 | Tee-Object -Variable buildOut | ForEach-Object { Write-Host $_ }
$buildCode = $LASTEXITCODE
$ErrorActionPreference = $prevEap
if ($buildCode -ne 0) {
    Write-Host ""
    Write-Host "❌ 构建失败（$Config / $Target），cmake/ninja 错误摘要（最后 30 行）：" -ForegroundColor Red
    @($buildOut) | Select-Object -Last 30 | ForEach-Object { Write-Host "  $_" -ForegroundColor Red }
    throw "构建失败（$Config / $Target）——真实错误见上方 cmake/ninja 输出"
}

# T-1023（D-133）：测试/工具 exe 已改到 bin\tools\（CMake 改输出目录后旧位置残留不会被自动清）。
# 旧位置残留会误导「双击旧程序」和产物检查，这里在构建成功后清掉 deskmate-selftest 的旧副本。
$oldSelftest = Join-Path $buildDir 'bin\deskmate-selftest.exe'
if (Test-Path $oldSelftest) {
    Remove-Item -Force $oldSelftest -ErrorAction SilentlyContinue
    Remove-Item -Force ($oldSelftest + '.manifest') -ErrorAction SilentlyContinue
    Write-Host "已清理旧位置残留：$buildDir\bin\deskmate-selftest.exe（T-1023 起在 bin\tools\）" -ForegroundColor DarkGray
}

# ── 构建新鲜度自检（T-291）──────────────────────────────────────────────
#
# 上面几步保证"配置是对的、构建跑过了"，但不能保证"产物是新的"——**增量构建会漏更新**。
# 这次实测到的具体漏更新：`build-ninja\bin\DeskMate.exe` 停在 14:19，而源码早就改过；
# `build-debug` 更极端，整个目录停在改名前的 12-14，`bin\` 里只有 SpiritPet.exe。
#
# 两个层次的原因要分开：
#   ① **目录层面**：没人跑 build.ps1（只改文档/只双击旧 exe）。selftest.ps1 会先调
#      本脚本再断言，所以"跑了自测"等于"产物是新的"；但绕过自测的路径没有任何检查。
#   ② **规则层面**：改名后旧目标不清理（已在上面处理）。
#
# 做法：构建完成后断言"产物 mtime >= 参与编译的输入里最新的 mtime"。
# 这是**事后自检**，不是构建优化——价值在于把"我以为构建过了"变成一句带时间戳的事实，
# 且在产物不代表源码时**大声失败**而不是让人双击一个旧程序。
#
# 判据只取**真正进入编译**的东西：源码目录（app/core/platform/integration/features/
# interfaces/ui）下的 .cpp/.h/.qml/.js，加上 ui 下的 .qrc/.rc，加上 CMakeLists.txt。
# 不取整个仓库：文档改动本来就不该触发重编译，把它算进去会让这条检查天天误报。
#
# ⚠ 已知的既存噪声（不是本检查要解决的问题，但会让本检查每次都"有话要说"）：
# 本仓库路径含中文（`F:\桌面宠物`），而 CMake 3.26 的 `cmake_transform_depfile`
# 在把 moc 依赖写进 `CMakeFiles/d/*.d` 时，**中文被写成 `F:/????`**（实测 23 处，
# 系统代码页 65001 也照样乱）。于是 ninja 找不到那些头文件，判定
# `DeskMate_autogen/mocs_compilation.cpp` 永远"脏"，**每次构建都重编那一个 .obj 再链接**，
# 稳定多花约 10 秒（本应为 0）。产物是对的（selftest 20/20 通过），只是慢。
# 这个缺陷与本次改动无关，也不能靠改本脚本修掉（换 CMake 版本或把仓库放到纯 ASCII
# 路径下才能根治）。写在这里是为了让下一个人看到"每次构建 10 秒"时知道原因，
# 而不是再来排查一遍。
# T-1023（D-133）：产物路径按目标映射——产品 DeskMate 在 bin\，测试/工具 exe 在 bin\tools\。
# 早先这里写死 bin\<Target>.exe：deskmate-selftest 在 bin\ 时能过，unit-tests/todo-intent-test
# 在 bin\tools\ 时会被误报「产物不存在」。现在与 CMakeLists 的 RUNTIME_OUTPUT_DIRECTORY 一一对应。
$outSub = if ($Target -eq 'DeskMate') { 'bin' } else { 'bin\tools' }
$exePath = Join-Path $buildDir "$outSub\$Target.exe"
if (-not (Test-Path $exePath)) { throw "构建声称成功，但产物不存在：$exePath（目标 $Target 的输出目录应为 $outSub）" }

$srcDirs = @('app', 'core', 'platform', 'integration', 'features', 'interfaces', 'ui')
# ⚠ T-917 修：**必须包含 .ico**。
# 这条检查原本只扫 .cpp/.h/.qml/.js/.qrc/.rc，漏了 .ico，于是出现过这种事：
#   `ui/assets/deskmate.ico` 21:39 换成了新版图标，
#   `build-ninja/CMakeFiles/DeskMate.dir/ui/assets/app.rc.res` 却还是 19:57 编的旧对象，
#   产物 mtime（22:11）晚于 .rc 但早于 .ico，检查判"新鲜"，实际图标是旧的。
# 结果是用户从 build-ninja/bin 打开的程序，任务栏/托盘/exe 三处都还是旧图，
# 而自测全绿、门禁全过——**没有任何一处会报警**。
# 教训：新鲜度判据必须覆盖"参与编译的**全部**输入"，rc 的输入不只是 .rc，还有它引用的图标。
$srcExts = @('.cpp', '.h', '.qml', '.js', '.qrc', '.rc', '.ico', '.ttf')
$newestSrc = Get-ChildItem -Path ($srcDirs | ForEach-Object { Join-Path $root $_ }) -Recurse -File -ErrorAction SilentlyContinue |
             Where-Object { $srcExts -contains $_.Extension } |
             Sort-Object LastWriteTime -Descending | Select-Object -First 1
$cmakeLists = Get-Item (Join-Path $root 'CMakeLists.txt')
$exeTime = (Get-Item $exePath).LastWriteTime

$newestInputTime = $exeTime
if ($newestSrc -and $newestSrc.LastWriteTime -gt $newestInputTime) { $newestInputTime = $newestSrc.LastWriteTime }
if ($cmakeLists.LastWriteTime -gt $newestInputTime) { $newestInputTime = $cmakeLists.LastWriteTime }

if ($newestInputTime -gt $exeTime) {
    # 输入比产物新 = 这次构建没有真正重编译产物。最常见的原因是 ninja 认为无事可做
    # 而输入其实变了（头文件没被依赖追踪到、或 mtime 被外部工具改过）。
    # **不静默放过**：这是"产物不代表当前源码"的确凿证据。
    $who = if ($newestSrc -and $newestSrc.LastWriteTime -eq $newestInputTime) {
               $newestSrc.FullName.Substring($root.Length + 1)
           } else { 'CMakeLists.txt' }
    Write-Host "❌ 产物比源码旧：$exePath" -ForegroundColor Red
    Write-Host ("   产物   " + $exeTime.ToString('yyyy-MM-dd HH:mm:ss')) -ForegroundColor Red
    Write-Host ("   最新输入 " + $newestInputTime.ToString('yyyy-MM-dd HH:mm:ss') + "  ← " + $who) -ForegroundColor Red
    throw "构建产物不是最新的，说明增量构建漏了更新。请删除 $buildDir 后重跑，或检查 $who 是否真的参与编译。"
}

Write-Host ("产物时间 " + $exeTime.ToString('yyyy-MM-dd HH:mm:ss') + "，不早于最新输入（" +
            $(if ($newestSrc) { $newestSrc.LastWriteTime.ToString('yyyy-MM-dd HH:mm:ss') } else { '无' }) + "）") -ForegroundColor DarkGray

Write-Host "✅ 构建成功：$buildDir\$outSub\$Target.exe" -ForegroundColor Green
