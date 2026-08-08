# ===================================================================
# PointMatchGuide Windows 一键打包脚本
#
# 功能：将 Release 版 pointmatchguide.exe 及其 Qt 运行库、插件、
#       VC 运行库、61850 内核配置，打包成可直接拷到其他 Windows
#       机器上运行的目录（并可生成 zip）。
#
# 用法：
#   .\package_windows.ps1               打包现有 Release 构建
#   .\package_windows.ps1 -Build        先构建（msvc2022-release preset）再打包
#   .\package_windows.ps1 -NoZip        只生成目录、不生成 zip
#   .\package_windows.ps1 -OutDir D:\x  指定输出根目录（默认：仓库上级的 dist）
#   .\package_windows.ps1 -QtBin "C:\Qt\5.15.2\msvc2019_64\bin"  指定 Qt bin
# ===================================================================
param(
    [switch]$Build,
    [switch]$NoZip,
    [string]$OutDir = "",
    [string]$QtBin   = ""
)

$ErrorActionPreference = 'Stop'

$RepoRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$SrcDir   = Join-Path $RepoRoot 'src'
$Version  = '1.1.0'

if (-not $QtBin) { $QtBin = 'C:\Qt\5.15.2\msvc2019_64\bin' }
$Windeploy = Join-Path $QtBin 'windeployqt.exe'

function Write-Step([string]$msg) { Write-Host "== $msg" -ForegroundColor Cyan }

# ---- 1) 可选：先构建 Release ----
if ($Build) {
    Write-Step '开始构建 Release（msvc2022-release）...'
    Push-Location $SrcDir
    try {
        cmake --build "out\build\msvc2022-release" --config Release
        if ($LASTEXITCODE -ne 0) { throw 'CMake 构建失败' }
    } finally {
        Pop-Location
    }
}

# ---- 2) 定位主程序 ----
Write-Step '定位 pointmatchguide.exe ...'
$candidates = New-Object System.Collections.ArrayList
if ($env:DEP_ROOT) { [void]$candidates.Add((Join-Path $env:DEP_ROOT 'bin\Release\pointmatchguide.exe')) }
[void]$candidates.Add((Join-Path $RepoRoot 'dep\bin\Release\pointmatchguide.exe'))
[void]$candidates.Add('D:\dep\bin\Release\pointmatchguide.exe')
[void]$candidates.Add((Join-Path $SrcDir 'out\build\msvc2022-release\Release\pointmatchguide.exe'))
$exe = $candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $exe) {
    throw '未找到 pointmatchguide.exe。请先构建 Release，或使用 -Build 参数自动构建。'
}
Write-Host "   使用: $exe"

# ---- 3) 组装发布目录 ----
if (-not $OutDir) { $OutDir = Join-Path (Split-Path -Parent $RepoRoot) 'dist' }
$pkgName = "PointMatchGuide_$Version"
$pkgRoot = Join-Path $OutDir $pkgName
$binDir  = Join-Path $pkgRoot 'bin'
$etcDir  = Join-Path $pkgRoot 'etc'
Write-Step "组装目录 $pkgRoot"
if (Test-Path $pkgRoot) { Remove-Item $pkgRoot -Recurse -Force }
New-Item -ItemType Directory -Path $binDir -Force | Out-Null
New-Item -ItemType Directory -Path $etcDir  -Force | Out-Null
Copy-Item $exe (Join-Path $binDir 'pointmatchguide.exe')

# ---- 4) windeployqt 收集 Qt 运行库与插件 ----
Write-Step 'windeployqt 收集 Qt 运行库...'
if (-not (Test-Path $Windeploy)) { throw "找不到 windeployqt: $Windeploy" }
& $Windeploy --release --no-compiler-runtime (Join-Path $binDir 'pointmatchguide.exe')
if ($LASTEXITCODE -ne 0) { throw 'windeployqt 执行失败' }

# ---- 5) VC 运行库（应用本地部署，目标机无需安装 vc_redist） ----
Write-Step '拷贝 VC 运行库...'
$vcDlls = @('vcruntime140.dll', 'vcruntime140_1.dll', 'msvcp140.dll', 'msvcp140_1.dll', 'msvcp140_2.dll', 'concrt140.dll')
foreach ($d in $vcDlls) {
    $sys = Join-Path $env:WINDIR "System32\$d"
    if (Test-Path $sys) { Copy-Item $sys (Join-Path $binDir $d) -Force }
}
# 顺带携带 vc_redist 安装包，目标机若仍缺运行库可手动安装
$redist = Get-ChildItem 'C:\Qt\vcredist\*VC_redist.x64.exe' -ErrorAction SilentlyContinue | Select-Object -First 1
if ($redist) { Copy-Item $redist.FullName (Join-Path $pkgRoot 'vcredist_x64.exe') }

# ---- 6) 61850 内核运行时配置（内核按 <exe>/../etc 查找，exe 位于包内 bin/，
#            故配置文件要放到包根目录的 etc/ 下） ----
Write-Step '拷贝 61850 内核配置...'
$exeDir = Split-Path -Parent $exe
$etcSrc = Join-Path (Split-Path -Parent $exeDir) 'etc'
if (-not (Test-Path $etcSrc)) { throw "找不到 61850 配置目录: $etcSrc" }
Copy-Item (Join-Path $etcSrc 'p61850.ini') $etcDir
Copy-Item (Join-Path $etcSrc '_SGCB.ini')  $etcDir

# ---- 7) 使用说明 ----
Write-Step '生成使用说明...'
$usage = @"
PointMatchGuide $Version 发布包
==============================

运行方式：
    双击 bin\pointmatchguide.exe 启动。

目录结构：
    bin\   主程序、Qt 运行库、平台插件、VC 运行库
    etc\   61850 仿真内核配置（p61850.ini / _SGCB.ini）
           * 必须与 bin\ 保持相对位置（内核按 <exe>/../etc 查找），请勿单独移动。
    vcredist_x64.exe   备用 VC 运行库安装包（正常情况下无需安装）

其它说明：
    应用配置库保存在当前用户目录（QStandardPaths::AppConfigLocation），
    项目数据库保存在工程目录，均不依赖本包内容。
"@
Set-Content -Path (Join-Path $pkgRoot '使用说明.txt') -Value $usage -Encoding UTF8

# ---- 8) 生成 zip ----
$zipPath = "$pkgRoot.zip"
if (-not $NoZip) {
    Write-Step "生成压缩包 $zipPath"
    if (Test-Path $zipPath) { Remove-Item $zipPath -Force }
    Compress-Archive -Path (Join-Path $pkgRoot '*') -DestinationPath $zipPath -Force
}

Write-Host ''
Write-Host '打包完成：' -ForegroundColor Green
Write-Host "  目录: $pkgRoot"
if (-not $NoZip) { Write-Host "  zip : $zipPath" }
