# 构建：设置 MSVC 环境变量 + CMake 构建（无需 vcvars，适用于沙箱环境）
# 用法：.\tools\dev\build.ps1 [-Config Release|Debug] [-Target SpiritPet]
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

if (-not (Test-Path $buildDir)) {
    $ninja = 'F:\Qt\Tools\Ninja\ninja.exe'
    $extra = if ($Config -eq 'Debug') { '-DCMAKE_BUILD_TYPE=Debug' } else { '' }
    cmake -S . -B $buildDir -G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" "-DCMAKE_PREFIX_PATH=$qt" $extra
    if ($LASTEXITCODE -ne 0) { throw "CMake 配置失败" }
}

cmake --build $buildDir --target $Target
if ($LASTEXITCODE -ne 0) { throw "构建失败（$Config / $Target）" }
Write-Host "✅ 构建成功：$buildDir\bin\$Target.exe" -ForegroundColor Green
