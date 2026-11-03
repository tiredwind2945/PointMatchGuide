$ErrorActionPreference = 'Stop'
$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../..'))
$batchPath = Join-Path $repoRoot 'packaging/package_windows.bat'
$batch = [IO.File]::ReadAllText($batchPath)
$scriptText = [regex]::Match($batch, '(?s)#PS_BEGIN#\r?\n(.*?)\r?\n#PS_END#').Groups[1].Value
if (-not $scriptText) { throw 'Embedded PowerShell entry point was not found.' }
$parseTokens = $null
$parseErrors = $null
$null = [Management.Automation.Language.Parser]::ParseInput($scriptText, [ref]$parseTokens, [ref]$parseErrors)
if ($parseErrors.Count) { throw "Embedded PowerShell parse errors: $parseErrors" }
Write-Host 'PASS: embedded BAT PowerShell entry point parses'

function Assert-True($Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
}
$testRoot = Join-Path ([IO.Path]::GetTempPath()) ('pmg_windows_entry_' + [guid]::NewGuid().ToString('N'))
$fixture = Join-Path $testRoot 'repository with spaces'
$sdk = Join-Path $fixture 'Qt/6.10.0/msvc2022_64'
$sdkBin = Join-Path $sdk 'bin'
$sdkQml = Join-Path $sdk 'qml'
$build = Join-Path $fixture '.build/qt6-release'
$output = Join-Path $fixture 'install/bin'
$entryPath = Join-Path $testRoot 'entry.ps1'
$helperPath = Join-Path $fixture 'packaging/windowsdependencies.ps1'
$powerShell = [Diagnostics.Process]::GetCurrentProcess().MainModule.FileName
$savedEnvironment = @{}
try {
    foreach ($directory in @($testRoot, $output, $build, $sdkBin, $sdkQml, (Split-Path -Parent $helperPath),
        (Join-Path $fixture 'src/ui/qml'), (Join-Path $fixture 'src/ui/widgets/qml'),
        (Join-Path $fixture 'windows/System32'))) {
        New-Item -ItemType Directory -Path $directory -Force | Out-Null
    }
    [IO.File]::WriteAllText($entryPath, $scriptText, (New-Object Text.UTF8Encoding($true)))
    $cache = @(
        "CMAKE_HOME_DIRECTORY:INTERNAL=$(Join-Path $fixture 'src')",
        'CMAKE_BUILD_TYPE:STRING=Release',
        'CMAKE_PROJECT_VERSION:STATIC=1.2.3',
        'BUILD_TESTING:BOOL=ON',
        "DEP_ROOT:PATH=$(Join-Path $fixture 'install')",
        "Qt6_DIR:PATH=$(Join-Path $sdk 'lib/cmake/Qt6')"
    ) -join "`n"
    Set-Content -LiteralPath (Join-Path $build 'CMakeCache.txt') -Value $cache
    Set-Content -LiteralPath (Join-Path $output 'pointmatchguide.exe') -Value 'application'
    Set-Content -LiteralPath (Join-Path $output 'Private.dll') -Value 'private dependency'
    Set-Content -LiteralPath (Join-Path $output 'unused.dll') -Value 'unused'
    Set-Content -LiteralPath (Join-Path $fixture 'src/ui/qml/main.qml') -Value @('import QtQuick', 'import QtQuick.Controls', 'import PointMatch.Window 1.0', 'import PointMatch.Document 1.0')
    Set-Content -LiteralPath (Join-Path $fixture 'src/ui/widgets/qml/combo.qml') -Value @('import QtQuick.Shapes', 'import PointMatch.Clipboard 1.0')
    New-Item -ItemType Directory -Path (Join-Path $sdkQml 'QtQuick/Controls/Basic') -Force | Out-Null
    Set-Content -LiteralPath (Join-Path $sdkQml 'QtQuick/Controls/Basic/Button.qml') -Value 'Button {}'
    foreach ($name in @('qmake.exe', 'windeployqt.exe', 'qtpaths.exe', 'qmlimportscanner.exe', 'Qt6Core.dll', 'Qt6Quick.dll', 'Qt6Svg.dll')) {
        Set-Content -LiteralPath (Join-Path $sdkBin $name) -Value $name
    }
    Set-Content -LiteralPath (Join-Path $fixture 'windows/System32/vcruntime140.dll') -Value 'VC runtime'
    Set-Content -LiteralPath (Join-Path $testRoot '7z.exe') -Value '7-Zip fixture'
    Set-Content -LiteralPath (Join-Path $testRoot '7zSD.sfx') -Value 'SFXMODULE'
    $realHelper = (Join-Path $repoRoot 'packaging/windowsdependencies.ps1').Replace("'", "''")
    $fakeTools = @'
function Find-PmgDumpbin { param([string]$Path) return 'Test-Dumpbin' }
function Get-PmgBinaryVersion {
    param([string]$Binary)
    return [pscustomobject]@{ IsDebug = $false; FileMajorPart = 6; FileMinorPart = 10; FileBuildPart = 0 }
}
function Get-PmgDllImports {
    param([string]$Binary, [string]$Dumpbin)
    switch ([IO.Path]::GetFileName($Binary)) {
        'pointmatchguide.exe' {
            if ($env:PMG_WINDOWS_FAILMODE -eq 'runtime') { return @('Qt7Core.dll') }
            return @('Qt6Core.dll', 'Qt6Quick.dll')
        }
        'basicplugin.dll' { return @('Private.dll', 'vcruntime140.dll') }
        'qsvg.dll' { return @('Qt6Svg.dll') }
        'qsvgicon.dll' { return @('Qt6Svg.dll') }
    }
    return @()
}
function Invoke-PmgTool {
    param([string]$Path, [string[]]$Arguments)
    if ([IO.Path]::GetFileName($Path) -eq 'qmake.exe') {
        switch ($Arguments[1]) {
            'QT_VERSION' { return '6.10.0' }
            'QT_INSTALL_BINS' { return Join-Path $env:PMG_WINDOWS_FIXTURE 'Qt/6.10.0/msvc2022_64/bin' }
            'QT_INSTALL_QML' { return Join-Path $env:PMG_WINDOWS_FIXTURE 'Qt/6.10.0/msvc2022_64/qml' }
        }
    }
    if ([IO.Path]::GetFileName($Path) -eq 'windeployqt.exe' -and $Arguments[0] -eq '--version') { return 'windeployqt 6.10.0' }
    foreach ($name in @('QML_IMPORT_PATH', 'QML2_IMPORT_PATH', 'QT_PLUGIN_PATH', 'QT_QPA_PLATFORM_PLUGIN_PATH')) {
        if ([Environment]::GetEnvironmentVariable($name, 'Process')) { throw "Unisolated deployment environment: $name" }
    }
    if ($Path -eq 'cmake') {
        $expected = @('--build', (Join-Path $env:PMG_WINDOWS_FIXTURE '.build/qt6-release'), '--config', 'Release', '--target', 'pointmatchguide')
        if (($Arguments -join '|') -ne ($expected -join '|')) { throw "Wrong build command: $Arguments" }
        if ($env:PMG_WINDOWS_FAILMODE -eq 'build') { throw 'Simulated CMake failure' }
        return 'Built only pointmatchguide Release'
    }
    $qmlRoot = Join-Path $env:PMG_WINDOWS_FIXTURE 'Qt/6.10.0/msvc2022_64/qml'
    $modules = @(
        @{ name = 'QtQuick'; type = 'module'; path = (Join-Path $qmlRoot 'QtQuick'); plugin = 'quickplugin' },
        @{ name = 'QtQuick.Controls'; type = 'module'; path = (Join-Path $qmlRoot 'QtQuick/Controls') },
        @{ name = 'QtQuick.Controls.Basic'; type = 'module'; path = (Join-Path $qmlRoot 'QtQuick/Controls/Basic'); plugin = 'basicplugin'; components = @((Join-Path $qmlRoot 'QtQuick/Controls/Basic/Button.qml')) },
        @{ name = 'QtQuick.Shapes'; type = 'module'; path = (Join-Path $qmlRoot 'QtQuick/Shapes') },
        @{ name = 'PointMatch.Window'; type = 'module' },
        @{ name = 'PointMatch.Document'; type = 'module' },
        @{ name = 'PointMatch.Clipboard'; type = 'module' },
        @{ name = 'QtQuick.Controls.macOS'; type = 'module' }
    )
    if ([IO.Path]::GetFileName($Path) -eq 'qmlimportscanner.exe') {
        if ($Arguments[1] -ne (Join-Path $env:PMG_WINDOWS_FIXTURE 'src/ui')) { throw 'QML scanner did not include both UI roots' }
        return ConvertTo-Json -InputObject $modules -Depth 5
    }
    if ([IO.Path]::GetFileName($Path) -eq 'windeployqt.exe') {
        if ($env:PMG_WINDOWS_FAILMODE -eq 'deploy') { throw 'Simulated windeployqt failure' }
        if ($Arguments -notcontains '--release' -or $Arguments -notcontains '--svg' -or $Arguments -contains '--ignore-library-errors') {
            throw 'Wrong deployment options'
        }
        $scanIndex = [Array]::IndexOf($Arguments, '--qmldir')
        if ($scanIndex -lt 0 -or $Arguments[$scanIndex + 1] -ne (Join-Path $env:PMG_WINDOWS_FIXTURE 'src/ui')) { throw 'Missing QML source deployment' }
        $bin = Split-Path -Parent $Arguments[-1]
        foreach ($plugin in @('platforms/qwindows.dll', 'sqldrivers/qsqlite.dll', 'sqldrivers/qsqlpsql.dll', 'imageformats/qsvg.dll', 'iconengines/qsvgicon.dll')) {
            $file = Join-Path $bin $plugin
            New-Item -ItemType Directory -Path (Split-Path -Parent $file) -Force | Out-Null
            Set-Content -LiteralPath $file -Value 'plugin'
        }
        foreach ($module in $modules | Where-Object { $_.path }) {
            $relative = [IO.Path]::GetFullPath($module.path).Substring([IO.Path]::GetFullPath($qmlRoot).Length + 1)
            $directory = Join-Path (Join-Path $bin 'qml') $relative
            New-Item -ItemType Directory -Path $directory -Force | Out-Null
            Set-Content -LiteralPath (Join-Path $directory 'qmldir') -Value $module.name
            if ($module.plugin) { Set-Content -LiteralPath (Join-Path $directory "$($module.plugin).dll") -Value 'QML plugin' }
        }
        if ($env:PMG_WINDOWS_FAILMODE -eq 'qml') { Remove-Item -LiteralPath (Join-Path $bin 'qml/QtQuick/Controls/Basic/basicplugin.dll') }
        return 'QML deployment fixture'
    }
    if ([IO.Path]::GetFileName($Path) -eq '7z.exe') {
        if ($env:PMG_WINDOWS_FAILMODE -eq 'archive') { throw 'Simulated 7-Zip failure' }
        Set-Content -LiteralPath $Arguments[3] -Value 'ARCHIVE'
        return '7-Zip fixture'
    }
    throw "Unexpected native tool: $Path"
}
'@
    [IO.File]::WriteAllText($helperPath, ". '$realHelper'`n$fakeTools", (New-Object Text.UTF8Encoding($true)))
    foreach ($name in @('PMG_WINDOWS_FIXTURE', 'PMG_WINDOWS_FAILMODE', 'WINDIR', 'QML_IMPORT_PATH', 'QML2_IMPORT_PATH', 'QT_PLUGIN_PATH', 'QT_QPA_PLATFORM_PLUGIN_PATH')) {
        $savedEnvironment[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
    }
    $env:PMG_WINDOWS_FIXTURE = $fixture
    $env:WINDIR = Join-Path $fixture 'windows'
    $env:QML_IMPORT_PATH = 'other-Qt-kit/qml'
    $env:QML2_IMPORT_PATH = 'other-Qt-kit/qml'
    $env:QT_PLUGIN_PATH = 'other-Qt-kit/plugins'
    $env:QT_QPA_PLATFORM_PLUGIN_PATH = 'other-Qt-kit/platforms'
    function Invoke-Entry {
        param([string[]]$ExtraArguments, [string]$FailureMode = '')
        $env:PMG_WINDOWS_FAILMODE = $FailureMode
        $outputText = & $powerShell -NoProfile -ExecutionPolicy Bypass -File $entryPath -RepoRoot $fixture `
            -SevenZip (Join-Path $testRoot '7z.exe') -SfxModule (Join-Path $testRoot '7zSD.sfx') @ExtraArguments 2>&1
        return [pscustomobject]@{ Code = $LASTEXITCODE; Text = ($outputText | Out-String) }
    }
    Assert-True (-not (Test-Path -LiteralPath (Join-Path $fixture '3rdparty'))) 'Fixture unexpectedly needs a third-party source directory'
    $result = Invoke-Entry -ExtraArguments @('-Directory', '-NoZip', '-Build')
    Assert-True ($result.Code -eq 0 -and $result.Text -like '*Package complete:*') "Directory packaging failed: $($result.Text)"
    $package = Join-Path $fixture 'dist/PointMatchGuide_1.2.3'
    foreach ($file in @('bin/pointmatchguide.exe', 'bin/Private.dll', 'bin/vcruntime140.dll', 'bin/sqldrivers/qsqlite.dll',
        'bin/qml/QtQuick/Controls/Basic/basicplugin.dll', 'bin/qml/QtQuick/Controls/Basic/Button.qml', 'bin/Qt6Svg.dll', 'bin/qt.conf')) {
        Assert-True (Test-Path -LiteralPath (Join-Path $package $file)) "Not deployed: $file"
    }
    Assert-True (-not (Test-Path -LiteralPath (Join-Path $package 'licenses'))) 'Removed license directory was deployed'
    Assert-True (Test-Path -LiteralPath (Join-Path $package 'etc') -PathType Container) 'No writable 61850 etc layout'
    Assert-True (-not (Test-Path -LiteralPath (Join-Path $package 'bin/unused.dll'))) 'Extraneous source DLL was copied'
    Assert-True (-not (Test-Path -LiteralPath (Join-Path $package 'bin/sqldrivers/qsqlpsql.dll'))) 'Unused SQL driver was copied'
    Assert-True (-not (Test-Path -LiteralPath "$package.zip")) '-NoZip produced a ZIP'
    Write-Host 'PASS: directory mode, explicit application-only build, QML/private/VC/SVG/SQLite closure and package-local default paths'

    $result = Invoke-Entry -ExtraArguments @('-Directory')
    Assert-True ($result.Code -eq 0 -and (Test-Path -LiteralPath "$package.zip")) "ZIP packaging failed: $($result.Text)"
    $result = Invoke-Entry
    $sfxPath = Join-Path $fixture 'dist/PointMatchGuide_1.2.3_standalone.exe'
    Assert-True ($result.Code -eq 0 -and (Test-Path -LiteralPath $sfxPath)) "Default SFX packaging failed: $($result.Text)"
    $sfxText = [IO.File]::ReadAllText($sfxPath)
    Assert-True ($sfxText -like '*SFXMODULE*RunProgram="bin\pointmatchguide.exe"*ARCHIVE*') 'Wrong SFX concatenation or launch path'
    Write-Host 'PASS: optional ZIP and default single-file SFX under repository dist using cached product version'

    $previousSfx = [IO.File]::ReadAllBytes($sfxPath)
    foreach ($failureMode in @('runtime', 'build', 'deploy', 'qml', 'archive')) {
        $arguments = @()
        if ($failureMode -eq 'build') { $arguments = @('-Build') }
        $result = Invoke-Entry -ExtraArguments $arguments -FailureMode $failureMode
        Assert-True ($result.Code -ne 0 -and $result.Text -notlike '*Package complete:*') "Failure was reported as success ($failureMode): $($result.Text)"
        Assert-True ([Convert]::ToBase64String([IO.File]::ReadAllBytes($sfxPath)) -eq [Convert]::ToBase64String($previousSfx)) "Previous SFX changed on failure: $failureMode"
        Assert-True (-not @(Get-ChildItem -LiteralPath (Join-Path $fixture 'dist') -Filter '.pmg_staging_*' -Force).Count) "Staging was not cleaned: $failureMode"
    }
    Write-Host 'PASS: Runtime/build/deployment/QML/archive failures return nonzero, preserve previous output and remove staging'
} finally {
    foreach ($name in $savedEnvironment.Keys) {
        [Environment]::SetEnvironmentVariable($name, $savedEnvironment[$name], 'Process')
    }
    if (Test-Path -LiteralPath $testRoot) { Remove-Item -LiteralPath $testRoot -Recurse -Force }
}
