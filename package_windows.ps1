# ===================================================================
# PointMatchGuide Windows 一键打包脚本
#
# 功能：将 Release 版 pointmatchguide.exe 及其 Qt 运行库、插件、
#       VC 运行库、61850 内核配置，打包成可直接拷到其他 Windows
#       机器上运行的目录（并可生成 zip）。
#
# 用法：
#   双击 package_windows.bat            等价于下面第 3 条（直接产出单文件 exe）
#   .\package_windows.ps1               打包现有 Release 构建（目录 + zip）
#   .\package_windows.ps1 -Build        先构建（msvc2022-release preset）再打包
#   .\package_windows.ps1 -NoZip        只生成目录、不生成 zip
#   .\package_windows.ps1 -Sfx          只输出单文件自解压版（一个 exe，双击即解压运行；
#                                       组装过程在系统临时目录完成，不留目录包/zip 等多余文件）
#   .\package_windows.ps1 -OutDir D:\x  指定输出根目录（默认：仓库上级的 dist）
#   .\package_windows.ps1 -QtBin "C:\Qt\5.15.2\msvc2019_64\bin"  指定 Qt bin
#   .\package_windows.ps1 -SevenZip "C:\Program Files\7-Zip\7z.exe"  指定 7-Zip
#   .\package_windows.ps1 -SfxModule "D:\x\7zSD.sfx"  指定 SFX 安装器模块
#                             （默认使用仓库 tools\7zSD.sfx，来自 7-Zip LZMA SDK）
# ===================================================================
param(
    [switch]$Build,
    [switch]$NoZip,
    [switch]$Sfx,
    [string]$OutDir  = "",
    [string]$QtBin   = "",
    [string]$SevenZip = "",
    [string]$SfxModule = ""
)

$ErrorActionPreference = 'Stop'

$RepoRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$SrcDir   = Join-Path $RepoRoot 'src'
$Version  = '1.1.0'

if (-not $QtBin) { $QtBin = 'C:\Qt\5.15.2\msvc2019_64\bin' }
if (-not $SevenZip) { $SevenZip = 'C:\Program Files\7-Zip\7z.exe' }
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
if ($Sfx) {
    # 单文件模式：组装全部放系统临时目录，最终只把拼好的 exe 写到输出目录，不留其它文件
    $pkgRoot = Join-Path $env:TEMP ("pmg_pkg_" + $PID)
} else {
    $pkgRoot = Join-Path $OutDir $pkgName
}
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

    单文件版（*_standalone.exe）：
        双击后自动解压到系统临时目录并启动主程序；
        关闭主程序后临时目录自动清理，不会残留文件。
        应用配置与工程数据保存在用户目录/工程目录，不受临时解压影响。

其它说明：
    应用配置库保存在当前用户目录（QStandardPaths::AppConfigLocation），
    项目数据库保存在工程目录，均不依赖本包内容。
"@
Set-Content -Path (Join-Path $pkgRoot '使用说明.txt') -Value $usage -Encoding UTF8

# ---- 8) 单文件自解压版（可选） ----
if ($Sfx) { $NoZip = $true }
$zipPath = "$pkgRoot.zip"
if (-not $NoZip) {
    Write-Step "生成压缩包 $zipPath"
    if (Test-Path $zipPath) { Remove-Item $zipPath -Force }
    Compress-Archive -Path (Join-Path $pkgRoot '*') -DestinationPath $zipPath -Force
}

# ---- 9) 单文件自解压版：7zSD.sfx（安装器模块）+ 配置 + 7z 数据 拼成单个 exe ----
$sfxExe = ""
if ($Sfx) {
    Write-Step '生成单文件自解压版...'
    if (-not (Test-Path $SevenZip)) { throw "找不到 7-Zip: $SevenZip" }
    if (-not $SfxModule) { $SfxModule = Join-Path $RepoRoot 'tools\7zSD.sfx' }
    if (-not (Test-Path $SfxModule)) {
        throw "找不到 SFX 模块: $SfxModule`n（请使用 -SfxModule 指定 7zSD.sfx，或从 7-Zip LZMA SDK 获取）"
    }

    # 工作文件放临时目录，避免污染包目录，也防止 7z 把自己打进归档
    $workDir = Join-Path $env:TEMP ("pmg_sfx_" + $PID)
    New-Item -ItemType Directory -Path $workDir -Force | Out-Null
    $cfgPath = Join-Path $workDir '_sfx_config.txt'
    $arcPath = Join-Path $workDir '_pkg.7z'
    $sfxExe  = Join-Path $OutDir "PointMatchGuide_${Version}_standalone.exe"
    # Sfx 模式的组装在临时目录，OutDir 不会随组装自动创建，写单文件前必须先建好
    New-Item -ItemType Directory -Path $OutDir -Force | Out-Null

    # 7zSD 安装器模块要求：配置以 ;!@Install@!UTF-8! 开头、UTF-8（无 BOM）编码。
    # Progress="no" 隐藏进度窗口；RunProgram 相对临时解压目录（即包内 bin\ 子路径）。
    $cfgLines = @(
        ';!@Install@!UTF-8!',
        "Title=`"PointMatchGuide $Version`"",
        'Progress="no"',
        'RunProgram="bin\pointmatchguide.exe"',
        ';!@InstallEnd@!'
    )
    $cfgText = ($cfgLines -join "`r`n") + "`r`n"
    [System.IO.File]::WriteAllText($cfgPath, $cfgText, (New-Object System.Text.UTF8Encoding($false)))

    # 以包目录为根压缩（归档根包含 bin\、etc\ 等），解压后内核按 <exe>/../etc 仍能找到配置。
    # vcredist 备用安装包不进单文件版（VC 运行库已随 bin\ 本地部署），避免徒增体积。
    Push-Location $pkgRoot
    try {
        & $SevenZip a -t7z -mx9 $arcPath '*' "-x!vcredist_x64.exe" | Out-Null
        if ($LASTEXITCODE -ne 0) { throw '7-Zip 压缩失败' }
    } finally {
        Pop-Location
    }

    # 拼接：7zSD.sfx + SFX 配置 + 7z 数据
    $sfxBytes  = [System.IO.File]::ReadAllBytes($SfxModule)
    $cfgBytes  = [System.IO.File]::ReadAllBytes($cfgPath)
    $arcBytes  = [System.IO.File]::ReadAllBytes($arcPath)
    $outBytes  = New-Object byte[] ($sfxBytes.Length + $cfgBytes.Length + $arcBytes.Length)
    [System.Buffer]::BlockCopy($sfxBytes, 0, $outBytes, 0, $sfxBytes.Length)
    [System.Buffer]::BlockCopy($cfgBytes, 0, $outBytes, $sfxBytes.Length, $cfgBytes.Length)
    [System.Buffer]::BlockCopy($arcBytes, 0, $outBytes, $sfxBytes.Length + $cfgBytes.Length, $arcBytes.Length)
    [System.IO.File]::WriteAllBytes($sfxExe, $outBytes)

    Remove-Item $workDir -Recurse -Force
    # 单文件模式：删掉临时组装目录，输出目录里只保留那一个 exe
    Remove-Item $pkgRoot -Recurse -Force
}

Write-Host ''
Write-Host '打包完成：' -ForegroundColor Green
if ($Sfx) {
    # 单文件模式：只产出那一个 exe，其余组装物均已清理
    Write-Host "  单文件 exe : $sfxExe"
} else {
    Write-Host "  目录: $pkgRoot"
    if (-not $NoZip) { Write-Host "  zip : $zipPath" }
}
