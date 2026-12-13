# 构建：设置 MSVC 环境变量 + CMake 构建（无需 vcvars，适用于沙箱环境）
# 用法：.\tools\dev\build.ps1 [-Config Release|Debug] [-Target SpiritPet]
[CmdletBinding()]
# 位置有讲究：[CmdletBinding()] 必须在 param(...) 之前。写在之后时
# PowerShell 静默忽略它（不报错、不生效），未声明的参数照样被丢弃。
# 证据不是"门禁跑完了"，而是"未知参数被拒绝"（T-261 / D-48）。
param(
    [ValidateSet('Release','Debug')][string]$Config = 'Release',
    [string]$Target = 'SpiritPet'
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
if ($needConfigure) {
    $ninja = 'F:\Qt\Tools\Ninja\ninja.exe'
    $extra = if ($Config -eq 'Debug') { '-DCMAKE_BUILD_TYPE=Debug' } else { '' }
    Write-Host "（重新）配置 CMake：$buildDir" -ForegroundColor DarkGray
    cmake -S . -B $buildDir -G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" "-DCMAKE_PREFIX_PATH=$qt" $extra
    if ($LASTEXITCODE -ne 0) { throw "CMake 配置失败" }
}

cmake --build $buildDir --target $Target
if ($LASTEXITCODE -ne 0) { throw "构建失败（$Config / $Target）" }
Write-Host "✅ 构建成功：$buildDir\bin\$Target.exe" -ForegroundColor Green
