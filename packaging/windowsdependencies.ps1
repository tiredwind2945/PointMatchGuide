# Read build metadata and PE imports without loading the application or its DLLs.
function Invoke-PmgTool {
    param([string]$Path, [string[]]$Arguments)
    # Windows PowerShell can turn native stderr into a terminating error even
    # when the tool succeeds. Keep diagnostics separate from stdout data.
    $ErrorActionPreference = 'Continue'
    $output = & $Path @Arguments 2>&1
    if ($LASTEXITCODE -ne 0) { throw "Tool failed (${Path}, exit ${LASTEXITCODE}): $output" }
    foreach ($line in $output) {
        if ($line -is [System.Management.Automation.ErrorRecord]) { Write-Host $line }
        else { $line }
    }
}

function Read-PmgCMakeCache {
    param([string]$BuildDirectory)
    $cachePath = Join-Path $BuildDirectory 'CMakeCache.txt'
    if (-not (Test-Path -LiteralPath $cachePath -PathType Leaf)) {
        throw "Release build cache not found: $cachePath. Configure the Qt 6 application first."
    }
    $cache = @{}
    foreach ($line in Get-Content -LiteralPath $cachePath -Encoding UTF8) {
        if ($line -match '^([^/#][^:=]*):[^=]+=(.*)$') { $cache[$Matches[1]] = $Matches[2] }
    }
    return $cache
}

function Resolve-PmgWindowsBuild {
    param([string]$RepoRoot, [string]$BuildDir, [string]$Exe)
    if (-not $BuildDir) { $BuildDir = Join-Path $RepoRoot '.build/qt6-release' }
    $BuildDir = [IO.Path]::GetFullPath($BuildDir)
    $cache = Read-PmgCMakeCache -BuildDirectory $BuildDir
    $source = [IO.Path]::GetFullPath((Join-Path $RepoRoot 'src')).TrimEnd([char[]]'\/')
    if (-not $cache['CMAKE_HOME_DIRECTORY'] -or
        [IO.Path]::GetFullPath($cache['CMAKE_HOME_DIRECTORY']).TrimEnd([char[]]'\/') -ine $source) {
        throw 'The build cache must belong to this repository production src directory.'
    }
    if (-not $cache['Qt6_DIR'] -or $cache['Qt6_DIR'] -match '-NOTFOUND$') {
        throw 'The build cache must select a valid Qt 6 SDK.'
    }
    $multiConfig = -not [string]::IsNullOrWhiteSpace($cache['CMAKE_CONFIGURATION_TYPES'])
    if ($multiConfig) {
        if (@($cache['CMAKE_CONFIGURATION_TYPES'] -split ';') -cnotcontains 'Release') {
            throw 'The build cache does not provide a Release configuration.'
        }
        # Production CMake redirects all runtime output into bin/debug when this is set,
        # including a multi-config generator's Release build. Do not select a stale bin/Release.
        if ($cache['CMAKE_BUILD_TYPE'] -ceq 'Debug') {
            throw 'Release packaging cannot use a multi-config cache with CMAKE_BUILD_TYPE=Debug.'
        }
    } elseif ($cache['CMAKE_BUILD_TYPE'] -cne 'Release') {
        throw 'Packaging requires a Release build cache.'
    }
    if (-not $cache['DEP_ROOT']) { throw 'The build cache has no DEP_ROOT output directory.' }
    if ($cache['CMAKE_PROJECT_VERSION'] -notmatch '^\d+\.\d+\.\d+$') { throw 'The build cache has no product version.' }
    $outputRoot = $cache['DEP_ROOT']
    if (-not [IO.Path]::IsPathRooted($outputRoot)) { $outputRoot = Join-Path $BuildDir $outputRoot }
    $relativeExe = 'bin/pointmatchguide.exe'
    if ($multiConfig) { $relativeExe = 'bin/Release/pointmatchguide.exe' }
    $expectedExe = [IO.Path]::GetFullPath((Join-Path $outputRoot $relativeExe))
    if (-not $Exe) { $Exe = $expectedExe }
    $Exe = [IO.Path]::GetFullPath($Exe)
    if ($Exe -match '[/\\]debug[/\\]' -or [IO.Path]::GetFileName($Exe) -ine 'pointmatchguide.exe') {
        throw 'Select the Release pointmatchguide.exe, not a debug or test executable.'
    }
    if ($Exe -ine $expectedExe) { throw '-Exe must match the Release executable from the selected build cache DEP_ROOT.' }
    $qtPrefix = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $cache['Qt6_DIR']))
    return [pscustomobject]@{
        BuildDirectory = $BuildDir
        Executable = $Exe
        QtBin = [IO.Path]::GetFullPath((Join-Path $qtPrefix 'bin'))
        Version = $cache['CMAKE_PROJECT_VERSION']
    }
}

function Get-PmgBinaryVersion {
    param([string]$Binary)
    return [Diagnostics.FileVersionInfo]::GetVersionInfo($Binary)
}

function Get-PmgQtSdk {
    param([string]$QtBin, [string]$ExpectedQtBin)
    if (-not $QtBin) { $QtBin = $ExpectedQtBin }
    $QtBin = [IO.Path]::GetFullPath($QtBin).TrimEnd([char[]]'\/')
    if ($ExpectedQtBin -and $QtBin -ine [IO.Path]::GetFullPath($ExpectedQtBin).TrimEnd([char[]]'\/')) {
        throw '-QtBin must match Qt6_DIR in the selected build cache.'
    }
    foreach ($name in @('qmake.exe', 'windeployqt.exe', 'Qt6Core.dll')) {
        if (-not (Test-Path -LiteralPath (Join-Path $QtBin $name) -PathType Leaf)) {
            throw "Required Qt 6 SDK file not found: $QtBin/$name"
        }
    }
    $qtPaths = @('qtpaths.exe', 'qtpaths6.exe') | ForEach-Object { Join-Path $QtBin $_ } |
        Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
    if (-not $qtPaths) { throw "Required Qt SDK qtpaths tool not found: $QtBin" }
    $qmake = Join-Path $QtBin 'qmake.exe'
    $versionText = (Invoke-PmgTool -Path $qmake -Arguments @('-query', 'QT_VERSION') | Out-String).Trim()
    if ($versionText -notmatch '^6\.\d+\.\d+$' -or [version]$versionText -lt [version]'6.8.0') {
        throw "Qt 6.8+ is required; qmake reports '$versionText'."
    }
    $reportedBin = (Invoke-PmgTool -Path $qmake -Arguments @('-query', 'QT_INSTALL_BINS') | Out-String).Trim()
    if (-not $reportedBin -or [IO.Path]::GetFullPath($reportedBin).TrimEnd([char[]]'\/') -ine $QtBin) {
        throw 'qmake does not belong to the selected Qt bin directory.'
    }
    $deploymentVersion = (Invoke-PmgTool -Path (Join-Path $QtBin 'windeployqt.exe') -Arguments @('--version') | Out-String).Trim()
    if ($deploymentVersion -notmatch '(?<![\d.])(\d+\.\d+\.\d+)(?![\d.])' -or $Matches[1] -ne $versionText) {
        throw "windeployqt version does not match qmake $versionText : $deploymentVersion"
    }
    $coreVersion = Get-PmgBinaryVersion -Binary (Join-Path $QtBin 'Qt6Core.dll')
    if ($coreVersion.IsDebug -or
        "$($coreVersion.FileMajorPart).$($coreVersion.FileMinorPart).$($coreVersion.FileBuildPart)" -ne $versionText) {
        throw "Qt6Core.dll does not match the Release Qt $versionText SDK."
    }
    $qmlDirectory = (Invoke-PmgTool -Path $qmake -Arguments @('-query', 'QT_INSTALL_QML') | Out-String).Trim()
    if (-not $qmlDirectory -or -not (Test-Path -LiteralPath $qmlDirectory -PathType Container)) {
        throw "Qt QML imports directory not found: $qmlDirectory"
    }
    $qtPrefix = [IO.Path]::GetFullPath((Split-Path -Parent $QtBin)).TrimEnd([char[]]'\/') + [IO.Path]::DirectorySeparatorChar
    if (-not [IO.Path]::GetFullPath($qmlDirectory).StartsWith($qtPrefix, [StringComparison]::OrdinalIgnoreCase)) {
        throw 'The QML imports directory must belong to the selected Qt SDK.'
    }
    $scanner = Join-Path $QtBin 'qmlimportscanner.exe'
    if (-not (Test-Path -LiteralPath $scanner -PathType Leaf)) {
        $scanner = Join-Path (Split-Path -Parent $QtBin) 'libexec/qmlimportscanner.exe'
    }
    if (-not (Test-Path -LiteralPath $scanner -PathType Leaf)) { throw 'Qt qmlimportscanner.exe not found.' }
    return [pscustomobject]@{
        BinDirectory = $QtBin
        Version = $versionText
        QmlDirectory = [IO.Path]::GetFullPath($qmlDirectory)
        Scanner = $scanner
        Windeploy = Join-Path $QtBin 'windeployqt.exe'
        QtPaths = $qtPaths
    }
}

function Assert-PmgReleaseBinary {
    param([string]$Binary, [string]$QtBin, [string]$QtVersion, [string[]]$Imports)
    if (-not (Test-Path -LiteralPath $Binary -PathType Leaf)) { throw "Runtime binary not found: $Binary" }
    $name = [IO.Path]::GetFileName($Binary)
    foreach ($dependency in @($name) + $Imports) {
        if ($dependency -match '^(?:Qt|QXlsxQt|Fcitx(?:\d+)?Qt)(\d+).*\.dll$' -and $Matches[1] -ne '6') {
            throw "Runtime must match Qt 6: $dependency ($Binary)"
        }
        if ($dependency -match '^(vcruntime\d+[^.]*d|msvcp\d+[^.]*d|ucrtbased)\.dll$') {
            throw "Debug runtime is forbidden: $dependency ($Binary)"
        }
        if ($dependency -match '^Qt6(.+)d\.dll$' -and $QtBin -and
            (Test-Path -LiteralPath (Join-Path $QtBin ("Qt6$($Matches[1]).dll")) -PathType Leaf)) {
            throw "Debug Qt runtime is forbidden: $dependency ($Binary)"
        }
    }
    $version = Get-PmgBinaryVersion -Binary $Binary
    if ($version.IsDebug) { throw "Debug binary is forbidden: $Binary" }
    if ($name -match '^Qt6.*\.dll$' -and $QtVersion -and
        "$($version.FileMajorPart).$($version.FileMinorPart).$($version.FileBuildPart)" -ne $QtVersion) {
        throw "Qt runtime version does not match selected SDK $QtVersion : $Binary"
    }
}

function Assert-PmgQmlExecutable {
    param([string]$Binary, [string]$Dumpbin, [string]$QtBin, [string]$QtVersion)
    $imports = @(Get-PmgDllImports -Binary $Binary -Dumpbin $Dumpbin)
    Assert-PmgReleaseBinary -Binary $Binary -QtBin $QtBin -QtVersion $QtVersion -Imports $imports
    if ($imports -inotcontains 'Qt6Core.dll' -or $imports -inotcontains 'Qt6Quick.dll') {
        throw 'The executable must be the dynamically linked Qt 6/QML application (Qt6Core and Qt6Quick).'
    }
    # Adjacent Qt DLLs may have been left by another kit. Reject them rather than mix SDKs.
    foreach ($name in $imports | Where-Object { $_ -match '^Qt6.*\.dll$' }) {
        $adjacent = Join-Path (Split-Path -Parent $Binary) $name
        if (Test-Path -LiteralPath $adjacent -PathType Leaf) {
            Assert-PmgReleaseBinary -Binary $adjacent -QtBin $QtBin -QtVersion $QtVersion
        }
    }
}

function Get-PmgQmlModules {
    param([string]$SourceDirectory, [string]$QmlDirectory, [string]$Scanner)
    # These types are registered by the executable and have no SDK module directory.
    $runtimeModules = @('PointMatch.Window', 'PointMatch.Document', 'PointMatch.Clipboard')
    # Preserve scanner output verbatim: Out-String wraps long JSON lines at the console width.
    $json = (Invoke-PmgTool -Path $Scanner -Arguments @('-rootPath', $SourceDirectory, '-importPath', $QmlDirectory)) -join "`n"
    try { $modules = $json | ConvertFrom-Json -ErrorAction Stop } catch { throw "Invalid qmlimportscanner result: $_" }
    $required = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::Ordinal)
    # Basic is selected in qmlmain.cpp rather than imported in a QML source.
    [void]$required.Add('QtQuick.Controls.Basic')
    foreach ($file in Get-ChildItem -LiteralPath $SourceDirectory -Filter '*.qml' -File -Recurse) {
        foreach ($line in Get-Content -LiteralPath $file.FullName -Encoding UTF8) {
            if ($line -match '^\s*import\s+([\w.]+)(?:\s|$)') {
                if ($runtimeModules -cnotcontains $Matches[1]) { [void]$required.Add($Matches[1]) }
            }
        }
    }
    foreach ($name in $required) {
        if (-not @($modules | Where-Object { $_.type -eq 'module' -and $_.name -ceq $name -and $_.path }).Count) {
            throw "Required QML import is unresolved: $name"
        }
    }
    $qmlRoot = [IO.Path]::GetFullPath($QmlDirectory).TrimEnd([char[]]'\/') + [IO.Path]::DirectorySeparatorChar
    foreach ($module in $modules | Where-Object { $_.type -eq 'module' }) {
        if ($runtimeModules -ccontains $module.name) { continue }
        if (-not $module.path) {
            # Qt Controls lists optional platform styles even on a different platform.
            if ($module.name -cmatch '^QtQuick\.Controls\.(macOS|iOS)(\.impl)?$' -and -not $required.Contains($module.name)) { continue }
            throw "QML module is unresolved: $($module.name)"
        }
        try { $sourcePath = [IO.Path]::GetFullPath($module.path) }
        catch { throw "Invalid QML module path for $($module.name): $($module.path) ($_)" }
        if (-not $sourcePath.StartsWith($qmlRoot, [StringComparison]::OrdinalIgnoreCase)) {
            throw "QML module is outside the selected Qt SDK: $sourcePath"
        }
        $module | Add-Member -NotePropertyName PackagePath -NotePropertyValue $sourcePath.Substring($qmlRoot.Length) -Force
        $module
    }
}

function Copy-PmgMissingQmlComponents {
    param([object[]]$Modules, [string]$QmlDirectory)
    foreach ($module in $Modules) {
        $prefix = [IO.Path]::GetFullPath($module.path).TrimEnd([char[]]'\/') + [IO.Path]::DirectorySeparatorChar
        $moduleDirectory = Join-Path $QmlDirectory $module.PackagePath
        foreach ($component in $module.components) {
            $source = [IO.Path]::GetFullPath($component)
            if (-not $source.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) {
                throw "QML component is outside its module: $component"
            }
            if (-not (Test-Path -LiteralPath $source -PathType Leaf)) {
                throw "QML component is missing from the selected Qt SDK: $component"
            }
            $destination = Join-Path $moduleDirectory $source.Substring($prefix.Length)
            if (-not (Test-Path -LiteralPath $destination -PathType Leaf)) {
                New-Item -ItemType Directory -Path (Split-Path -Parent $destination) -Force | Out-Null
                Copy-Item -LiteralPath $source -Destination $destination -ErrorAction Stop
            }
        }
    }
}

function Assert-PmgQmlDeployment {
    param([object[]]$Modules, [string]$QmlDirectory)
    foreach ($module in $Modules) {
        $moduleDirectory = Join-Path $QmlDirectory $module.PackagePath
        if (-not (Test-Path -LiteralPath (Join-Path $moduleDirectory 'qmldir') -PathType Leaf)) {
            throw "Deployed QML module is missing: $($module.name) ($moduleDirectory)"
        }
        if ($module.plugin -and -not (Test-Path -LiteralPath (Join-Path $moduleDirectory "$($module.plugin).dll") -PathType Leaf)) {
            throw "Deployed QML plugin is missing: $($module.name)/$($module.plugin).dll"
        }
        foreach ($component in $module.components) {
            $prefix = [IO.Path]::GetFullPath($module.path).TrimEnd([char[]]'\/') + [IO.Path]::DirectorySeparatorChar
            $fullComponent = [IO.Path]::GetFullPath($component)
            if (-not $fullComponent.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) {
                throw "QML component is outside its module: $component"
            }
            if (-not (Test-Path -LiteralPath (Join-Path $moduleDirectory $fullComponent.Substring($prefix.Length)) -PathType Leaf)) {
                throw "Deployed QML component is missing: $component"
            }
        }
    }
}

function Find-PmgDumpbin {
    param([string]$Path)
    if ($Path) {
        if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { throw "dumpbin not found: $Path" }
        return $Path
    }
    $command = Get-Command dumpbin.exe -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere) {
        $installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if ($LASTEXITCODE -eq 0 -and $installation) {
            $toolsRoot = Join-Path $installation 'VC\Tools\MSVC'
            $versions = Get-ChildItem -LiteralPath $toolsRoot -Directory | Sort-Object { [version]$_.Name } -Descending
            foreach ($version in $versions) {
                $candidate = Join-Path $version.FullName 'bin\Hostx64\x64\dumpbin.exe'
                if (Test-Path -LiteralPath $candidate) { return $candidate }
            }
        }
    }
    throw 'dumpbin.exe not found. Install MSVC C++ tools or pass -Dumpbin <path>.'
}

function Get-PmgDllImports {
    param([string]$Binary, [string]$Dumpbin)
    $output = & $Dumpbin /nologo /dependents $Binary 2>&1
    if ($LASTEXITCODE -ne 0) { throw "Cannot inspect dependencies of ${Binary}: $output" }
    foreach ($line in $output) {
        if ("$line" -match '^\s*([^\s\\/:]+\.dll)\s*$') { $Matches[1] }
    }
}

function Select-PmgQtSqlitePlugin {
    param([string]$PluginDirectory)
    $sqlitePlugin = Join-Path $PluginDirectory 'qsqlite.dll'
    if (-not (Test-Path -LiteralPath $sqlitePlugin -PathType Leaf)) {
        throw "Required Qt SQLite plugin not found: $sqlitePlugin"
    }
    Get-ChildItem -LiteralPath $PluginDirectory -Filter '*.dll' -File |
        Where-Object { $_.Name -ine 'qsqlite.dll' } |
        Remove-Item -Force
}

function Copy-PmgRuntimeDependencies {
    param(
        [string[]]$EntryFiles,
        [string]$Destination,
        [string[]]$SearchDirectories,
        [string]$Dumpbin,
        [string]$QtBin,
        [string]$QtVersion,
        [string]$SystemDirectory = (Join-Path $env:WINDIR 'System32')
    )
    $pending = New-Object 'System.Collections.Generic.Queue[string]'
    $visited = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    foreach ($entry in $EntryFiles) { $pending.Enqueue($entry) }
    while ($pending.Count -gt 0) {
        $binary = $pending.Dequeue()
        if (-not $visited.Add([IO.Path]::GetFullPath($binary))) { continue }
        $imports = @(Get-PmgDllImports -Binary $binary -Dumpbin $Dumpbin)
        Assert-PmgReleaseBinary -Binary $binary -QtBin $QtBin -QtVersion $QtVersion -Imports $imports
        foreach ($name in $imports) {
            # API-set names are Windows loader contracts, not redistributable files.
            if ($name -match '^(api-ms-|ext-ms-)') { continue }
            $source = $null
            $directories = @($Destination, (Split-Path -Parent $binary)) + $SearchDirectories
            # Qt libraries must come from the selected SDK (or its already deployed, patched copy).
            if ($name -match '^Qt6.*\.dll$' -and $QtBin) { $directories = @($Destination, $QtBin) }
            foreach ($directory in $directories) {
                $candidate = Join-Path $directory $name
                if (Test-Path -LiteralPath $candidate -PathType Leaf) {
                    $source = $candidate
                    break
                }
            }
            if (-not $source) {
                $systemFile = Join-Path $SystemDirectory $name
                # Keep VC runtime app-local; other Windows components stay on the OS.
                if (Test-Path -LiteralPath $systemFile -PathType Leaf) {
                    if ($name -match '^(vcruntime140[^.]*|msvcp140[^.]*|concrt140)\.dll$') {
                        $source = $systemFile
                    } elseif ($name -notmatch '^Qt[56].*\.dll$') { continue }
                }
            }
            if (-not $source) { throw "Missing runtime dependency '$name' required by '$binary'." }
            Assert-PmgReleaseBinary -Binary $source -QtBin $QtBin -QtVersion $QtVersion
            $target = Join-Path $Destination $name
            if ([IO.Path]::GetFullPath($source) -ne [IO.Path]::GetFullPath($target)) {
                Copy-Item -LiteralPath $source -Destination $target -Force -ErrorAction Stop
            }
            $pending.Enqueue($target)
        }
    }
}

# Publish the directory and ZIP as one group, preserving both previous artifacts on failure.
function Publish-PmgArtifacts {
    param([object[]]$Artifacts)
    $records = New-Object System.Collections.ArrayList
    $destinations = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    foreach ($artifact in $Artifacts) {
        if (-not (Test-Path -LiteralPath $artifact.Source)) { throw "Package staging artifact is missing: $($artifact.Source)" }
        if (-not $destinations.Add([IO.Path]::GetFullPath($artifact.Destination))) { throw 'Duplicate package publish destination.' }
        $parent = Split-Path -Parent $artifact.Destination
        New-Item -ItemType Directory -Path $parent -Force | Out-Null
        [void]$records.Add([pscustomobject]@{
            Source = $artifact.Source
            Destination = $artifact.Destination
            Backup = Join-Path $parent ('.pmg_previous_' + [guid]::NewGuid().ToString('N'))
            BackedUp = $false
            Published = $false
        })
    }
    try {
        foreach ($record in $records) {
            if (Test-Path -LiteralPath $record.Destination) {
                Move-Item -LiteralPath $record.Destination -Destination $record.Backup -ErrorAction Stop
                $record.BackedUp = $true
            }
            Move-Item -LiteralPath $record.Source -Destination $record.Destination -ErrorAction Stop
            $record.Published = $true
        }
    } catch {
        $failure = $_
        $rollbackErrors = New-Object System.Collections.ArrayList
        for ($index = $records.Count - 1; $index -ge 0; --$index) {
            $record = $records[$index]
            try {
                if ($record.Published) { Move-Item -LiteralPath $record.Destination -Destination $record.Source -ErrorAction Stop }
                if ($record.BackedUp) { Move-Item -LiteralPath $record.Backup -Destination $record.Destination -ErrorAction Stop }
            } catch { [void]$rollbackErrors.Add("$($_.Exception.Message); previous artifact: $($record.Backup)") }
        }
        if ($rollbackErrors.Count) { throw "Package publish failed: $failure. Rollback failed: $($rollbackErrors -join '; ')" }
        throw $failure
    }
    foreach ($record in $records | Where-Object { $_.BackedUp }) {
        # A cleanup failure does not invalidate the fully published package; preserve its backup.
        try { Remove-Item -LiteralPath $record.Backup -Recurse -Force -ErrorAction Stop }
        catch { Write-Warning "Published package; could not remove previous backup $($record.Backup): $_" }
    }
}
