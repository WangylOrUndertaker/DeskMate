# 一键生成安装包（T-904）：构建 Release -> windeployqt 部署 Qt 运行库 -> Inno Setup 编译
# 用法：.\tools\dev\build-installer.ps1 [-SkipBuild]
#   -SkipBuild  跳过编译，直接用现有 build-ninja\bin 打包（改 .iss 后快速重打包）
# 产出：dist\DeskMate-Setup-<版本>.exe（版本号取自 CMakeLists.txt 的 project(... VERSION x.y.z)）
# 前置：Inno Setup 6（winget install --id JRSoftware.InnoSetup --exact）+ Qt 的 windeployqt
[CmdletBinding()]
# 位置有讲究：[CmdletBinding()] 必须在 param(...) 之前。写在之后时
# PowerShell 静默忽略它（不报错、不生效），未声明的参数照样被丢弃。
# 证据不是"门禁跑完了"，而是"未知参数被拒绝"（T-261 / D-48）。
param(
    [switch]$SkipBuild
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root

$qt = 'F:\Qt\5.15.2\msvc2019_64'
$binDir = Join-Path $root 'build-ninja\bin'
$iscc = "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe"
if (-not (Test-Path $iscc)) { $iscc = 'C:\Program Files (x86)\Inno Setup 6\ISCC.exe' }
if (-not (Test-Path $iscc)) {
    throw "未找到 Inno Setup 6。请先安装：winget install --id JRSoftware.InnoSetup --exact"
}
if (-not (Test-Path (Join-Path $qt 'bin\windeployqt.exe'))) { throw "未找到 windeployqt：$qt" }

# 版本号只认 CMakeLists.txt 一处，避免安装包版本与程序版本不一致
$cmakeText = Get-Content (Join-Path $root 'CMakeLists.txt') -Raw
if ($cmakeText -notmatch 'project\(\s*\w+\s+VERSION\s+(\d+\.\d+\.\d+)') { throw '无法从 CMakeLists.txt 解析版本号' }
$version = $Matches[1]

if (-not $SkipBuild) {
    & (Join-Path $PSScriptRoot 'build.ps1') -Config Release -Target DeskMate
}

$exe = Join-Path $binDir 'DeskMate.exe'
if (-not (Test-Path $exe)) { throw "找不到 $exe，请先去掉 -SkipBuild 构建一次" }

# 部署 Qt 运行库 + QML 模块到 exe 同目录（安装包 [Files] 直接打包这个目录）
# 原生工具的 stderr 警告（如 windeployqt 的 VCINSTALLDIR 提示）不能触发 Stop 中断
$windeployqt = Join-Path $qt 'bin\windeployqt.exe'
$prevEap = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
& $windeployqt $exe --qmldir (Join-Path $root 'ui\qml') --no-system-d3d-compiler --no-opengl-sw --no-translations --release 2>&1 | Out-Null
$wdqExit = $LASTEXITCODE
$ErrorActionPreference = $prevEap
if ($wdqExit -ne 0) { throw "windeployqt 部署失败（退出码 $wdqExit）" }

# 安装包不能带上开发/测试用的工具，只保留程序运行所需文件。
# T-1023（D-133）：构建输出已分层——bin\ 只放产品运行所需（DeskMate.exe + Qt 运行库/插件），
# 测试/工具 exe 一律在 bin\tools\；这里仍排除 tools 作防御（若将来有人把东西放回 bin\ 也挡住）。
$staging = Join-Path $root 'build-ninja\installer-staging'
if (Test-Path $staging) { Remove-Item $staging -Recurse -Force }
New-Item $staging -ItemType Directory | Out-Null
Get-ChildItem $binDir | Where-Object { $_.Name -ne 'tools' } | Copy-Item -Destination $staging -Recurse

# 瘦身：windeployqt 按"可能用到"部署，下面这些是程序确定不用的（QML 只用 Basic 样式，
# 无虚拟键盘/远程对象/SVG，SQL 只用 QSQLITE）。删掉后安装包体积约减半。
$trim = @(
    'virtualkeyboard',      # Qt 虚拟键盘（触屏输入用，桌面宠物不需要）
    'qmltooling',           # QML 调试器插件
    'QtQuick\Controls.2\Imagine',   # 只用 Basic 样式
    'QtQuick\Controls.2\Material',
    'QtQuick\Controls.2\Universal',
    'QtQuick\Controls.2\Fusion',
    'Qt5VirtualKeyboard*.dll',
    'Qt5RemoteObjects*.dll',
    'Qt5Svg*.dll',
    'iconengines\qsvgicon.dll',
    'imageformats\qsvg.dll',
    'imageformats\qicns.dll',
    'imageformats\qtiff.dll',
    'imageformats\qwbmp.dll',
    'imageformats\qwebp.dll',
    'imageformats\qtga.dll',
    'sqldrivers\qsqlodbc.dll',
    'sqldrivers\qsqlpsql.dll',
    # 3D 相关（T-215 起宠物已改为逐帧 sprite sheet 图片，Main.qml 不再 import QtQuick3D，
    # PetView.qml 根节点也已从 Node 改为 Item）。windeployqt 仍会按"库存在"部署这些，
    # 实测打包进去 20+MB 无用内容——这正是"不需要的东西清理干净"要处理的部分。
    'QtQuick3D*',
    'Qt5Quick3D*.dll',
    'Qt5Quick3DRuntimeRender*.dll',
    'Qt5Quick3DUtils*.dll',
    'Qt5Quick3DAssetImport*.dll',
    'Qt5Quick3DParticle*.dll',
    'scenegraph\qsgd3d12backend.dll',
    'scenegraph\qsgsoftwarebackend.dll',
    'd3dcompiler_*.dll',
    'assimp*.dll'
)
$removed = 0
foreach ($t in $trim) {
    # 用 -Path 通配解析（支持 *.dll 这类模式），逐个删除匹配到的文件或目录
    Get-ChildItem -Path (Join-Path $staging $t) -ErrorAction SilentlyContinue | ForEach-Object {
        Remove-Item $_.FullName -Recurse -Force
        $removed++
    }
}
Write-Host "瘦身：移除 $removed 项不需要的组件"

$dist = Join-Path $root 'dist'
New-Item $dist -ItemType Directory -Force | Out-Null
& $iscc "/DAppVersion=$version" "/DSourceDir=$staging" "/DOutputDir=$dist" (Join-Path $root 'installer\DeskMate.iss')
if ($LASTEXITCODE -ne 0) { throw "Inno Setup 编译失败" }

$setup = Join-Path $dist "DeskMate-Setup-$version.exe"
if (-not (Test-Path $setup)) { throw "安装包未生成：$setup" }
$size = [math]::Round((Get-Item $setup).Length / 1MB, 2)
Write-Host "✅ 安装包已生成：$setup（$size MB）" -ForegroundColor Green
