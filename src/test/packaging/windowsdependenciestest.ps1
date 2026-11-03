$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../../packaging/windowsdependencies.ps1')
$testRoot = Join-Path ([IO.Path]::GetTempPath()) ('pmg_dependencies_' + [guid]::NewGuid().ToString('N'))
$source = Join-Path $testRoot 'source files'
$destination = Join-Path $testRoot 'bundle'
$system = Join-Path $testRoot 'system'
New-Item -ItemType Directory -Path $source, $destination, $system | Out-Null

function Assert-True($Condition, $Message) {
    if (-not $Condition) { throw $Message }
}
function Test-Dumpbin {
    param($NoLogo, $Dependents, $Binary)
    $global:LASTEXITCODE = $script:dumpbinStatus
    'File Type: EXECUTABLE IMAGE'
    '  Image has the following dependencies:'
    foreach ($name in $script:imports[[IO.Path]::GetFileName($Binary)]) { "    $name" }
    '  Summary'
}
function Invoke-Collection {
    Copy-PmgRuntimeDependencies -EntryFiles @((Join-Path $source 'app.exe')) `
        -Destination $destination -SearchDirectories @($source) -Dumpbin Test-Dumpbin -SystemDirectory $system
}
function Expect-Failure([string]$Expected) {
    try { Invoke-Collection } catch {
        Assert-True ($_.Exception.Message -like "*$Expected*") "Unexpected error: $_"
        return
    }
    throw "Expected failure: $Expected"
}
function Expect-ActionFailure([scriptblock]$Action, [string]$Expected) {
    try { $null = & $Action } catch {
        Assert-True ($_.Exception.Message -like "*$Expected*") "Unexpected error: $_"
        return
    }
    throw "Expected failure: $Expected"
}
try {
    $toolOutput = @(Invoke-PmgTool -Path $env:ComSpec -Arguments @('/c', 'echo result & echo warning 1>&2 & exit /b 0'))
    Assert-True ($toolOutput.Count -eq 1 -and $toolOutput[0].Trim() -eq 'result') 'Native stderr warning corrupted stdout or failed the tool'
    Expect-ActionFailure { Invoke-PmgTool -Path $env:ComSpec -Arguments @('/c', 'echo failure 1>&2 & exit /b 7') } 'exit 7'
    Write-Host 'PASS: native stderr warnings and nonzero exit codes'
    foreach ($name in @('app.exe', 'ZXing.dll', 'QXlsxQt6.dll', 'Private.dll', 'unused.dll')) {
        Set-Content -LiteralPath (Join-Path $source $name) -Value $name
    }
    Set-Content -LiteralPath (Join-Path $system 'kernel32.dll') -Value 'system'
    Set-Content -LiteralPath (Join-Path $system 'vcruntime140.dll') -Value 'VC runtime'
    $script:dumpbinStatus = 0
    $script:imports = @{
        'app.exe' = @('ZXing.dll', 'QXlsxQt6.dll', 'kernel32.dll', 'api-ms-win-crt-runtime-l1-1-0.dll')
        'ZXing.dll' = @('Private.dll')
        'QXlsxQt6.dll' = @('Private.dll', 'vcruntime140.dll')
        'Private.dll' = @('ZXing.dll')
    }
    Invoke-Collection
    foreach ($name in @('ZXing.dll', 'QXlsxQt6.dll', 'Private.dll', 'vcruntime140.dll')) {
        Assert-True (Test-Path -LiteralPath (Join-Path $destination $name)) "Not copied: $name"
    }
    Assert-True ((Get-Content -LiteralPath (Join-Path $destination 'QXlsxQt6.dll')) -eq 'QXlsxQt6.dll') 'Wrong QXlsx content'
    Assert-True (-not (Test-Path -LiteralPath (Join-Path $destination 'unused.dll'))) 'Copied unused DLL'
    Assert-True (-not (Test-Path -LiteralPath (Join-Path $destination 'kernel32.dll'))) 'Copied Windows DLL'
    Write-Host 'PASS: direct/transitive/cyclic dependencies, spaced paths, VC runtime, system exclusions'

    $script:imports['app.exe'] = @()
    Invoke-Collection
    Write-Host 'PASS: static build with no DLL imports'

    $script:imports['app.exe'] = @('Missing.dll')
    Expect-Failure 'Missing.dll'
    $script:imports['app.exe'] = @('QXlsxMissing.dll')
    Expect-Failure 'QXlsxMissing.dll'
    Write-Host 'PASS: missing runtime stops packaging'

    $script:dumpbinStatus = 1
    Expect-Failure 'Cannot inspect dependencies'
    $script:dumpbinStatus = 0
    Write-Host 'PASS: inspection failure stops packaging'

    $plugin = Join-Path $destination 'plugins/qsqlite.dll'
    New-Item -ItemType Directory -Path (Split-Path -Parent $plugin) | Out-Null
    Set-Content -LiteralPath $plugin -Value 'plugin'
    Set-Content -LiteralPath (Join-Path $source 'PluginSupport.dll') -Value 'support'
    $script:imports['qsqlite.dll'] = @('PluginSupport.dll')
    Copy-PmgRuntimeDependencies -EntryFiles @($plugin) -Destination $destination `
        -SearchDirectories @($source) -Dumpbin Test-Dumpbin -SystemDirectory $system
    Assert-True (Test-Path -LiteralPath (Join-Path $destination 'PluginSupport.dll')) 'Missing plugin dependency'
    Write-Host 'PASS: plugin dependency collected independently'

    $sqlPluginDirectory = Join-Path $testRoot 'sqldrivers'
    New-Item -ItemType Directory -Path $sqlPluginDirectory | Out-Null
    foreach ($name in @('qsqlite.dll', 'qsqlodbc.dll', 'qsqlpsql.dll')) {
        Set-Content -LiteralPath (Join-Path $sqlPluginDirectory $name) -Value $name
    }
    Select-PmgQtSqlitePlugin -PluginDirectory $sqlPluginDirectory
    Assert-True (Test-Path -LiteralPath (Join-Path $sqlPluginDirectory 'qsqlite.dll')) `
        'SQLite plugin was removed'
    Assert-True (-not (Test-Path -LiteralPath (Join-Path $sqlPluginDirectory 'qsqlodbc.dll'))) `
        'ODBC plugin was retained'
    Assert-True (-not (Test-Path -LiteralPath (Join-Path $sqlPluginDirectory 'qsqlpsql.dll'))) `
        'PostgreSQL plugin was retained'
    Remove-Item -LiteralPath (Join-Path $sqlPluginDirectory 'qsqlite.dll')
    try {
        Select-PmgQtSqlitePlugin -PluginDirectory $sqlPluginDirectory
        throw 'Expected missing SQLite plugin failure'
    } catch {
        Assert-True ($_.Exception.Message -like '*Required Qt SQLite plugin not found*') `
            "Unexpected SQLite plugin error: $_"
    }
    Write-Host 'PASS: only required SQLite SQL plugin is retained'

    $script:imports['app.exe'] = @('Qt7Core.dll')
    Expect-Failure 'Runtime must match Qt 6'
    $script:imports['app.exe'] = @('QXlsxQt7.dll')
    Expect-Failure 'Runtime must match Qt 6'
    $script:imports['app.exe'] = @('ucrtbased.dll')
    Expect-Failure 'Debug runtime is forbidden'
    Write-Host 'PASS: Mismatched and debug runtime imports stop packaging'

    $repo = Join-Path $testRoot 'repo'
    $build = Join-Path $repo '.build/qt6-release'
    $sdk = Join-Path $testRoot 'Qt/6.10.0/msvc2022_64'
    $qtBin = Join-Path $sdk 'bin'
    $qtQml = Join-Path $sdk 'qml'
    New-Item -ItemType Directory -Path (Join-Path $repo 'src'), $build, $qtBin, $qtQml -Force | Out-Null
    $cachePath = Join-Path $build 'CMakeCache.txt'
    $cacheText = @(
        "CMAKE_HOME_DIRECTORY:INTERNAL=$(Join-Path $repo 'src')",
        'CMAKE_BUILD_TYPE:STRING=Release',
        'CMAKE_PROJECT_VERSION:STATIC=1.2.3',
        'BUILD_TESTING:BOOL=ON',
        "DEP_ROOT:PATH=$(Join-Path $testRoot 'custom output')",
        "Qt6_DIR:PATH=$(Join-Path $sdk 'lib/cmake/Qt6')"
    ) -join "`n"
    Set-Content -LiteralPath $cachePath -Value $cacheText
    $selection = Resolve-PmgWindowsBuild -RepoRoot $repo
    Assert-True ($selection.Executable -eq (Join-Path $testRoot 'custom output/bin/pointmatchguide.exe')) 'Wrong Release output'
    Assert-True ($selection.QtBin -eq $qtBin -and $selection.Version -eq '1.2.3') 'Wrong SDK/product version'
    Set-Content -LiteralPath $cachePath -Value ($cacheText + "`nCMAKE_CONFIGURATION_TYPES:STRING=Debug;Release")
    $multiSelection = Resolve-PmgWindowsBuild -RepoRoot $repo
    Assert-True ($multiSelection.Executable -eq (Join-Path $testRoot 'custom output/bin/Release/pointmatchguide.exe')) 'Wrong multi-config output'
    Set-Content -LiteralPath $cachePath -Value ($cacheText.Replace('=Release', '=Debug') + "`nCMAKE_CONFIGURATION_TYPES:STRING=Debug;Release")
    Expect-ActionFailure { Resolve-PmgWindowsBuild -RepoRoot $repo } 'multi-config cache with CMAKE_BUILD_TYPE=Debug'
    Set-Content -LiteralPath $cachePath -Value ($cacheText.Replace('=Release', '=Debug'))
    Expect-ActionFailure { Resolve-PmgWindowsBuild -RepoRoot $repo } 'requires a Release'
    Set-Content -LiteralPath $cachePath -Value ($cacheText.Replace("Qt6_DIR:PATH=$(Join-Path $sdk 'lib/cmake/Qt6')", 'Qt6_DIR:PATH=Qt6_DIR-NOTFOUND'))
    Expect-ActionFailure { Resolve-PmgWindowsBuild -RepoRoot $repo } 'valid Qt 6 SDK'
    Set-Content -LiteralPath $cachePath -Value ($cacheText.Replace((Join-Path $repo 'src'), (Join-Path $repo 'src/test')))
    Expect-ActionFailure { Resolve-PmgWindowsBuild -RepoRoot $repo } 'production src'
    Set-Content -LiteralPath $cachePath -Value $cacheText
    Expect-ActionFailure { Resolve-PmgWindowsBuild -RepoRoot $repo -Exe (Join-Path $repo 'old/bin/pointmatchguide.exe') } 'must match the Release executable'
    Expect-ActionFailure { Resolve-PmgWindowsBuild -RepoRoot $repo -Exe (Join-Path $repo 'install/bin/debug/pointmatchguide.exe') } 'not a debug or test'
    Expect-ActionFailure { Resolve-PmgWindowsBuild -RepoRoot $repo -BuildDir (Join-Path $repo 'missing') } 'Release build cache not found'
    Write-Host 'PASS: production cache, Release config, DEP_ROOT, matching executable, default Qt 6 and cached product version'

    foreach ($name in @('qmake.exe', 'windeployqt.exe', 'qtpaths.exe', 'qmlimportscanner.exe', 'Qt6Core.dll', 'Qt6Quick.dll', 'Qt6Quick3D.dll')) {
        Set-Content -LiteralPath (Join-Path $qtBin $name) -Value $name
    }
    $script:qtVersion = '6.10.0'
    $script:deploymentVersion = '6.10.0'
    $script:binaryVersion = [version]'6.10.0'
    $script:reportedBin = $qtBin
    $script:reportedQml = $qtQml
    $script:scannerResult = '[]'
    function Invoke-PmgTool {
        param([string]$Path, [string[]]$Arguments)
        switch ([IO.Path]::GetFileName($Path)) {
            'qmake.exe' {
                switch ($Arguments[1]) {
                    'QT_VERSION' { return $script:qtVersion }
                    'QT_INSTALL_BINS' { return $script:reportedBin }
                    'QT_INSTALL_QML' { return $script:reportedQml }
                }
            }
            'windeployqt.exe' { return "windeployqt $script:deploymentVersion" }
            'qmlimportscanner.exe' { return $script:scannerResult }
        }
        throw "Unexpected tool: $Path $Arguments"
    }
    function Get-PmgBinaryVersion {
        param([string]$Binary)
        return [pscustomobject]@{
            IsDebug = $false
            FileMajorPart = $script:binaryVersion.Major
            FileMinorPart = $script:binaryVersion.Minor
            FileBuildPart = $script:binaryVersion.Build
        }
    }
    $qt = Get-PmgQtSdk -ExpectedQtBin $qtBin
    Assert-True ($qt.Version -eq '6.10.0' -and $qt.QmlDirectory -eq $qtQml) 'Wrong Qt SDK'
    Expect-ActionFailure { Get-PmgQtSdk -QtBin (Join-Path $testRoot 'other') -ExpectedQtBin $qtBin } 'must match Qt6_DIR'
    $script:qtVersion = '7.0.0'
    Expect-ActionFailure { Get-PmgQtSdk -ExpectedQtBin $qtBin } 'Qt 6.8+'
    $script:qtVersion = '6.7.3'
    Expect-ActionFailure { Get-PmgQtSdk -ExpectedQtBin $qtBin } 'Qt 6.8+'
    $script:qtVersion = '6.10.0'
    $script:deploymentVersion = '6.9.0'
    Expect-ActionFailure { Get-PmgQtSdk -ExpectedQtBin $qtBin } 'version does not match'
    $script:deploymentVersion = '6.10.0'
    $script:binaryVersion = [version]'6.9.0'
    Expect-ActionFailure { Get-PmgQtSdk -ExpectedQtBin $qtBin } 'Qt6Core.dll does not match'
    $script:binaryVersion = [version]'6.10.0'
    $script:reportedQml = $source
    Expect-ActionFailure { Get-PmgQtSdk -ExpectedQtBin $qtBin } 'must belong to the selected Qt SDK'
    $script:reportedQml = $qtQml
    Assert-PmgReleaseBinary -Binary (Join-Path $source 'app.exe') -QtBin $qtBin -Imports @('Qt6Quick3D.dll')
    Expect-ActionFailure { Assert-PmgReleaseBinary -Binary (Join-Path $source 'app.exe') -QtBin $qtBin -Imports @('Qt6Cored.dll') } 'Debug Qt runtime'
    $script:imports['app.exe'] = @('Qt6Core.dll', 'Qt6Quick.dll')
    Assert-PmgQmlExecutable -Binary (Join-Path $source 'app.exe') -Dumpbin Test-Dumpbin -QtBin $qtBin -QtVersion '6.10.0'
    $script:imports['app.exe'] = @('Qt6Core.dll', 'Qt6Network.dll')
    Expect-ActionFailure { Assert-PmgQmlExecutable -Binary (Join-Path $source 'app.exe') -Dumpbin Test-Dumpbin -QtBin $qtBin } 'Qt 6/QML application'
    Write-Host 'PASS: Qt 6.8 minimum, matching qmake/deploy/runtime SDK, actual QML executable, debug rejection and legitimate Quick3D name'

    $qmlSource = Join-Path $repo 'src/ui'
    New-Item -ItemType Directory -Path $qmlSource -Force | Out-Null
    Set-Content -LiteralPath (Join-Path $qmlSource 'main.qml') -Value @('import QtQuick', 'import QtQuick.Controls',
        'import PointMatch.Window 1.0', 'import PointMatch.Document 1.0', 'import PointMatch.Clipboard 1.0')
    $modules = @(
        @{ name = 'QtQuick'; type = 'module'; path = (Join-Path $qtQml 'QtQuick'); plugin = 'qtquick2plugin' },
        @{ name = 'QtQuick.Controls'; type = 'module'; path = (Join-Path $qtQml 'QtQuick/Controls') },
        @{ name = 'QtQuick.Controls.Basic'; type = 'module'; path = (Join-Path $qtQml 'QtQuick/Controls/Basic'); components = @((Join-Path $qtQml 'QtQuick/Controls/Basic/Button.qml')) },
        @{ name = 'QtQuick.Controls.macOS'; type = 'module' },
        @{ name = 'PointMatch.Window'; type = 'module' },
        @{ name = 'PointMatch.Document'; type = 'module' },
        @{ name = 'PointMatch.Clipboard'; type = 'module' },
        @{ name = 'controls'; type = 'directory'; path = $qmlSource }
    )
    $script:scannerResult = ConvertTo-Json -InputObject $modules -Depth 5
    $resolvedModules = @(Get-PmgQmlModules -SourceDirectory $qmlSource -QmlDirectory $qtQml -Scanner $qt.Scanner)
    Assert-True ($resolvedModules.Count -eq 3) 'Wrong resolved QML module closure'
    $qmlDestination = Join-Path $destination 'qml'
    foreach ($module in $resolvedModules) {
        $directory = Join-Path $qmlDestination $module.PackagePath
        New-Item -ItemType Directory -Path $directory -Force | Out-Null
        Set-Content -LiteralPath (Join-Path $directory 'qmldir') -Value $module.name
        if ($module.plugin) { Set-Content -LiteralPath (Join-Path $directory "$($module.plugin).dll") -Value 'plugin' }
    }
    Set-Content -LiteralPath (Join-Path $qmlDestination 'QtQuick/Controls/Basic/Button.qml') -Value 'Button {}'
    Assert-PmgQmlDeployment -Modules $resolvedModules -QmlDirectory $qmlDestination
    Remove-Item -LiteralPath (Join-Path $qmlDestination 'QtQuick/Controls/Basic/Button.qml')
    Expect-ActionFailure { Assert-PmgQmlDeployment -Modules $resolvedModules -QmlDirectory $qmlDestination } 'QML component is missing'
    $sdkComponent = Join-Path $qtQml 'QtQuick/Controls/Basic/Button.qml'
    New-Item -ItemType Directory -Path (Split-Path -Parent $sdkComponent) -Force | Out-Null
    Expect-ActionFailure { Copy-PmgMissingQmlComponents -Modules $resolvedModules -QmlDirectory $qmlDestination } 'missing from the selected Qt SDK'
    Set-Content -LiteralPath $sdkComponent -Value 'Button {}'
    Copy-PmgMissingQmlComponents -Modules $resolvedModules -QmlDirectory $qmlDestination
    Assert-PmgQmlDeployment -Modules $resolvedModules -QmlDirectory $qmlDestination
    $outsideModule = [pscustomobject]@{ path = (Join-Path $qtQml 'QtQuick'); PackagePath = 'QtQuick'; components = @((Join-Path $qtQml 'outside.qml')) }
    Expect-ActionFailure { Copy-PmgMissingQmlComponents -Modules @($outsideModule) -QmlDirectory $qmlDestination } 'outside its module'
    Remove-Item -LiteralPath (Join-Path $qmlDestination 'QtQuick/qtquick2plugin.dll')
    Expect-ActionFailure { Assert-PmgQmlDeployment -Modules $resolvedModules -QmlDirectory $qmlDestination } 'QML plugin is missing'
    $script:scannerResult = ConvertTo-Json -InputObject @($modules | Where-Object { $_.name -ne 'QtQuick.Controls.Basic' }) -Depth 5
    Expect-ActionFailure { Get-PmgQmlModules -SourceDirectory $qmlSource -QmlDirectory $qtQml -Scanner $qt.Scanner } 'Required QML import is unresolved'
    $script:scannerResult = ConvertTo-Json -InputObject ($modules + @{ name = 'Unknown.Module'; type = 'module' }) -Depth 5
    Expect-ActionFailure { Get-PmgQmlModules -SourceDirectory $qmlSource -QmlDirectory $qtQml -Scanner $qt.Scanner } 'QML module is unresolved'
    $script:scannerResult = ConvertTo-Json -InputObject ($modules + @{ name = 'PointMatch.Unknown'; type = 'module' }) -Depth 5
    Expect-ActionFailure { Get-PmgQmlModules -SourceDirectory $qmlSource -QmlDirectory $qtQml -Scanner $qt.Scanner } 'QML module is unresolved: PointMatch.Unknown'
    $script:scannerResult = ConvertTo-Json -InputObject $modules -Depth 5
    $unknownImport = Join-Path $qmlSource 'unknownruntime.qml'
    Set-Content -LiteralPath $unknownImport -Value 'import PointMatch.Unknown 1.0'
    Expect-ActionFailure { Get-PmgQmlModules -SourceDirectory $qmlSource -QmlDirectory $qtQml -Scanner $qt.Scanner } 'Required QML import is unresolved: PointMatch.Unknown'
    Remove-Item -LiteralPath $unknownImport
    $modules[0].path = $qmlSource
    $script:scannerResult = ConvertTo-Json -InputObject $modules -Depth 5
    Expect-ActionFailure { Get-PmgQmlModules -SourceDirectory $qmlSource -QmlDirectory $qtQml -Scanner $qt.Scanner } 'outside the selected Qt SDK'
    $script:scannerResult = 'not json'
    Expect-ActionFailure { Get-PmgQmlModules -SourceDirectory $qmlSource -QmlDirectory $qtQml -Scanner $qt.Scanner } 'Invalid qmlimportscanner result'
    Write-Host 'PASS: source imports and Basic, C++ module exception, optional platform styles, QML closure, plugin/component validation and bad scanner output'

    $publishRoot = Join-Path $testRoot 'publish'
    New-Item -ItemType Directory -Path $publishRoot | Out-Null
    $oldDirectory = Join-Path $publishRoot 'package'
    $newDirectory = Join-Path $publishRoot 'staged'
    New-Item -ItemType Directory -Path $oldDirectory, $newDirectory | Out-Null
    Set-Content -LiteralPath (Join-Path $oldDirectory 'marker') -Value 'old directory'
    Set-Content -LiteralPath (Join-Path $newDirectory 'marker') -Value 'new directory'
    $oldZip = Join-Path $publishRoot 'package.zip'
    $newZip = Join-Path $publishRoot 'staged.zip'
    Set-Content -LiteralPath $oldZip -Value 'old zip'
    Set-Content -LiteralPath $newZip -Value 'new zip'
    function Move-Item {
        param([string]$LiteralPath, [string]$Destination, $ErrorAction)
        if ($LiteralPath -eq $newZip) { throw 'Simulated second artifact publish failure' }
        Microsoft.PowerShell.Management\Move-Item -LiteralPath $LiteralPath -Destination $Destination -ErrorAction Stop
    }
    $artifacts = @(@{ Source = $newDirectory; Destination = $oldDirectory }, @{ Source = $newZip; Destination = $oldZip })
    Expect-ActionFailure { Publish-PmgArtifacts -Artifacts $artifacts } 'second artifact publish failure'
    Assert-True ((Get-Content -LiteralPath (Join-Path $oldDirectory 'marker')) -eq 'old directory') 'Previous directory was not restored'
    Assert-True ((Get-Content -LiteralPath $oldZip) -eq 'old zip') 'Previous ZIP was not restored'
    Assert-True (-not @(Get-ChildItem -LiteralPath $publishRoot -Filter '.pmg_previous_*' -Force).Count) 'Rollback left a backup'
    Remove-Item Function:Move-Item
    Publish-PmgArtifacts -Artifacts $artifacts
    Assert-True ((Get-Content -LiteralPath (Join-Path $oldDirectory 'marker')) -eq 'new directory') 'New directory was not published'
    Assert-True ((Get-Content -LiteralPath $oldZip) -eq 'new zip') 'New ZIP was not published'
    Write-Host 'PASS: grouped directory/ZIP publish and rollback preserves both previous artifacts'

    $script:imports['app.exe'] = @('unused.dll')
    function Copy-Item { throw 'Simulated copy failure' }
    Expect-Failure 'Simulated copy failure'
    Write-Host 'PASS: copy failure stops packaging'
} finally {
    # Only delete the unique temporary test directory after checking its parent.
    $resolvedRoot = [IO.Path]::GetFullPath($testRoot)
    $tempParent = [IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd([char[]]'\/')
    if ((Split-Path -Parent $resolvedRoot) -eq $tempParent -and
        (Split-Path -Leaf $resolvedRoot) -like 'pmg_dependencies_*') {
        Remove-Item -LiteralPath $resolvedRoot -Recurse -Force
    }
}
