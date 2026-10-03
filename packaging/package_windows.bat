@echo off
rem PointMatchGuide Qt 6/QML Release packaging (default: single-file SFX).
rem -BuildDir <dir>  configured application build (default .build\qt6-release)
rem -Build           build only pointmatchguide in Release before packaging
rem -Exe <path>      explicit Release pointmatchguide.exe
rem -QtBin <dir>     must match Qt6_DIR in the selected CMake cache
rem -Directory       output a directory and ZIP instead of the default SFX
rem -NoZip           directory only (use with -Directory)
rem -OutDir <dir>    output root (default repository dist\)
rem -SevenZip <exe> -SfxModule <path> -Dumpbin <exe>  optional tool overrides
chcp 65001 >nul
setlocal
for %%I in ("%~dp0..") do set "ROOT=%%~fI"
set "PMG_PACKAGE_SOURCE=%~f0"
set "PMG_PACKAGE_SCRIPT=%TEMP%\pmg_package_%RANDOM%_%RANDOM%.ps1"
powershell -NoProfile -ExecutionPolicy Bypass -Command "$l=Get-Content -LiteralPath $env:PMG_PACKAGE_SOURCE -Encoding UTF8;$s=($l|Select-String -SimpleMatch ('#PS_'+'BEGIN#')).LineNumber;$e=($l|Select-String -SimpleMatch ('#PS_'+'END#')).LineNumber;if(-not $s -or -not $e){exit 1};$l[$s..($e-2)]|Set-Content -LiteralPath $env:PMG_PACKAGE_SCRIPT -Encoding UTF8"
if errorlevel 1 (
    echo Failed to extract the packaging script.
    exit /b 1
)
powershell -NoProfile -ExecutionPolicy Bypass -File "%PMG_PACKAGE_SCRIPT%" -RepoRoot "%ROOT%" %*
set "EXITCODE=%ERRORLEVEL%"
del "%PMG_PACKAGE_SCRIPT%" >nul 2>&1
echo.
if not "%EXITCODE%"=="0" (
    echo Packaging FAILED with exit code %EXITCODE%.
) else (
    echo Packaging done.
)
pause
exit /b %EXITCODE%
#PS_BEGIN#
param(
    [switch]$Build,
    [switch]$Directory,
    [switch]$NoZip,
    [switch]$Sfx = $true,
    [string]$BuildDir = '',
    [Alias('ExePath')][string]$Exe = '',
    [string]$OutDir = '',
    [string]$QtBin = '',
    [string]$SevenZip = '',
    [string]$SfxModule = '',
    [string]$Dumpbin = '',
    [string]$RepoRoot = ''
)
$ErrorActionPreference = 'Stop'
$stageRoot = $null
$savedEnvironment = @{}
try {
    if (-not $RepoRoot) { throw 'RepoRoot is required; run packaging/package_windows.bat.' }
    $RepoRoot = [IO.Path]::GetFullPath($RepoRoot)
    $SrcDir = Join-Path $RepoRoot 'src'
    . (Join-Path $RepoRoot 'packaging/windowsdependencies.ps1')
    $buildInfo = Resolve-PmgWindowsBuild -RepoRoot $RepoRoot -BuildDir $BuildDir -Exe $Exe
    $qt = Get-PmgQtSdk -QtBin $QtBin -ExpectedQtBin $buildInfo.QtBin
    $Version = $buildInfo.Version
    $Dumpbin = Find-PmgDumpbin -Path $Dumpbin
    if ($Directory) { $Sfx = $false }
    if ($Sfx) {
        if (-not $SevenZip) { $SevenZip = Join-Path $env:ProgramFiles '7-Zip/7z.exe' }
        if (-not (Test-Path -LiteralPath $SevenZip -PathType Leaf)) { throw "7-Zip not found: $SevenZip" }
        if (-not $SfxModule) { $SfxModule = Join-Path $RepoRoot 'packaging/tools/7zSD.sfx' }
        if (-not (Test-Path -LiteralPath $SfxModule -PathType Leaf)) { throw "SFX module not found: $SfxModule" }
    }
    # Do not let another kit's environment redirect Qt tools or the import scanner.
    foreach ($name in @('PATH', 'QML_IMPORT_PATH', 'QML2_IMPORT_PATH', 'QT_PLUGIN_PATH', 'QT_QPA_PLATFORM_PLUGIN_PATH')) {
        $savedEnvironment[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
        [Environment]::SetEnvironmentVariable($name, $null, 'Process')
    }
    $env:PATH = $qt.BinDirectory + [IO.Path]::PathSeparator + $savedEnvironment['PATH']
    if ($Build) {
        Write-Host "Building Release target in $($buildInfo.BuildDirectory)..."
        Invoke-PmgTool -Path 'cmake' -Arguments @('--build', $buildInfo.BuildDirectory, '--config', 'Release', '--target', 'pointmatchguide') | Out-Host
    }
    $exePath = $buildInfo.Executable
    Assert-PmgQmlExecutable -Binary $exePath -Dumpbin $Dumpbin -QtBin $qt.BinDirectory -QtVersion $qt.Version
    Write-Host "Packaging Qt $($qt.Version) Release: $exePath"
    # workflow.qrc includes both ui/qml and ui/widgets/qml; scan their common root.
    $qmlSource = Join-Path $SrcDir 'ui'
    $qmlModules = @(Get-PmgQmlModules -SourceDirectory $qmlSource -QmlDirectory $qt.QmlDirectory -Scanner $qt.Scanner)
    if (-not $OutDir) { $OutDir = Join-Path $RepoRoot 'dist' }
    $OutDir = [IO.Path]::GetFullPath($OutDir)
    New-Item -ItemType Directory -Path $OutDir -Force | Out-Null
    $stageRoot = Join-Path $OutDir ('.pmg_staging_' + [guid]::NewGuid().ToString('N'))
    $pkgName = "PointMatchGuide_$Version"
    $pkgRoot = Join-Path $stageRoot $pkgName
    $binDir = Join-Path $pkgRoot 'bin'
    $etcDir = Join-Path $pkgRoot 'etc'
    New-Item -ItemType Directory -Path $binDir, $etcDir -Force | Out-Null
    Copy-Item -LiteralPath $exePath -Destination (Join-Path $binDir 'pointmatchguide.exe') -ErrorAction Stop
    Copy-Item -LiteralPath (Join-Path $RepoRoot '3rdparty/licenses') -Destination (Join-Path $pkgRoot 'licenses') -Recurse -ErrorAction Stop
    $runtimeSearchDirectories = @((Split-Path -Parent $exePath), $qt.BinDirectory)
    Copy-PmgRuntimeDependencies -EntryFiles @($exePath) -Destination $binDir `
        -SearchDirectories $runtimeSearchDirectories -Dumpbin $Dumpbin -QtBin $qt.BinDirectory -QtVersion $qt.Version
    Write-Host 'Deploying Qt libraries, QML imports and plugins...'
    Invoke-PmgTool -Path $qt.Windeploy -Arguments @('--release', '--force', '--no-compiler-runtime', '--svg',
        '--qtpaths', $qt.QtPaths, '--qmldir', $qmlSource, '--qml-deploy-dir', (Join-Path $binDir 'qml'),
        (Join-Path $binDir 'pointmatchguide.exe')) | Out-Host
    Select-PmgQtSqlitePlugin -PluginDirectory (Join-Path $binDir 'sqldrivers')
    foreach ($plugin in @('platforms/qwindows.dll', 'imageformats/qsvg.dll', 'iconengines/qsvgicon.dll')) {
        if (-not (Test-Path -LiteralPath (Join-Path $binDir $plugin) -PathType Leaf)) {
            throw "Required Qt plugin not deployed: $plugin"
        }
    }
    Assert-PmgQmlDeployment -Modules $qmlModules -QmlDirectory (Join-Path $binDir 'qml')
    # Qt plugins (including all nested QML DLLs) are independent dynamic-load entries.
    $runtimeEntries = @((Join-Path $binDir 'pointmatchguide.exe')) + @(
        Get-ChildItem -LiteralPath $binDir -Filter '*.dll' -Recurse -File | ForEach-Object { $_.FullName }
    )
    Copy-PmgRuntimeDependencies -EntryFiles $runtimeEntries -Destination $binDir `
        -SearchDirectories $runtimeSearchDirectories -Dumpbin $Dumpbin -QtBin $qt.BinDirectory -QtVersion $qt.Version
    # Pin default lookups to the package; user Qt/QML environment overrides still apply.
    @('[Paths]', 'Prefix=.', 'Plugins=.', 'QmlImports=qml') |
        Set-Content -LiteralPath (Join-Path $binDir 'qt.conf') -Encoding ASCII
    $usage = @"
PointMatchGuide $Version (Qt $($qt.Version) / QML)
Run bin\pointmatchguide.exe.
Keep bin\ and etc\ together. The 61850 service creates etc\p61850.ini on first start;
the directory package must be extracted into a location writable by the current user.
The standalone EXE extracts into a temporary writable directory and starts the program.
Application configuration and project databases stay in their user/project directories.
"@
    Set-Content -LiteralPath (Join-Path $pkgRoot 'usage.txt') -Value $usage -Encoding UTF8
    if ($Sfx) {
        Write-Host 'Creating the single-file package...'
        $cfgPath = Join-Path $stageRoot 'sfx_config.txt'
        $arcPath = Join-Path $stageRoot 'package.7z'
        $cfgText = (@(';!@Install@!UTF-8!', "Title=`"PointMatchGuide $Version`"", 'Progress="no"',
            'RunProgram="bin\pointmatchguide.exe"', ';!@InstallEnd@!') -join "`r`n") + "`r`n"
        [IO.File]::WriteAllText($cfgPath, $cfgText, (New-Object Text.UTF8Encoding($false)))
        Push-Location $pkgRoot
        try { Invoke-PmgTool -Path $SevenZip -Arguments @('a', '-t7z', '-mx9', $arcPath, '*') | Out-Host }
        finally { Pop-Location }
        $sfxStaged = Join-Path $stageRoot "${pkgName}_standalone.exe"
        $outputStream = [IO.File]::Create($sfxStaged)
        try {
            foreach ($part in @($SfxModule, $cfgPath, $arcPath)) {
                $partStream = [IO.File]::OpenRead($part)
                try { $partStream.CopyTo($outputStream) } finally { $partStream.Dispose() }
            }
        } finally { $outputStream.Dispose() }
        $sfxExe = Join-Path $OutDir "${pkgName}_standalone.exe"
        Publish-PmgArtifacts -Artifacts @([pscustomobject]@{ Source = $sfxStaged; Destination = $sfxExe })
        $publishedPaths = @($sfxExe)
    } else {
        $directoryPath = Join-Path $OutDir $pkgName
        if (-not $NoZip) {
            $zipStaged = Join-Path $stageRoot "$pkgName.zip"
            Compress-Archive -Path (Join-Path $pkgRoot '*') -DestinationPath $zipStaged -ErrorAction Stop
        }
        $artifacts = @([pscustomobject]@{ Source = $pkgRoot; Destination = $directoryPath })
        $publishedPaths = @($directoryPath)
        if (-not $NoZip) {
            $zipPath = Join-Path $OutDir "$pkgName.zip"
            $artifacts += [pscustomobject]@{ Source = $zipStaged; Destination = $zipPath }
            $publishedPaths += $zipPath
        }
        Publish-PmgArtifacts -Artifacts $artifacts
    }
} catch {
    Write-Host "Packaging failed: $_" -ForegroundColor Red
    exit 1
} finally {
    foreach ($name in $savedEnvironment.Keys) {
        [Environment]::SetEnvironmentVariable($name, $savedEnvironment[$name], 'Process')
    }
    if ($stageRoot -and (Test-Path -LiteralPath $stageRoot)) {
        Remove-Item -LiteralPath $stageRoot -Recurse -Force -ErrorAction Stop
    }
}
Write-Host "Package complete: $($publishedPaths -join ', ')" -ForegroundColor Green
#PS_END#
