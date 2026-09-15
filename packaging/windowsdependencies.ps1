# Read PE imports without loading or executing the application or its DLLs.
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
        [string]$SystemDirectory = (Join-Path $env:WINDIR 'System32')
    )
    $pending = New-Object 'System.Collections.Generic.Queue[string]'
    $visited = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    foreach ($entry in $EntryFiles) { $pending.Enqueue($entry) }
    while ($pending.Count -gt 0) {
        $binary = $pending.Dequeue()
        if (-not $visited.Add([IO.Path]::GetFullPath($binary))) { continue }
        foreach ($name in @(Get-PmgDllImports -Binary $binary -Dumpbin $Dumpbin)) {
            # API-set names are Windows loader contracts, not redistributable files.
            if ($name -match '^(api-ms-|ext-ms-)') { continue }
            $source = $null
            foreach ($directory in @($Destination, (Split-Path -Parent $binary)) + $SearchDirectories) {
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
                    } else { continue }
                }
            }
            if (-not $source) { throw "Missing runtime dependency '$name' required by '$binary'." }
            $target = Join-Path $Destination $name
            if ([IO.Path]::GetFullPath($source) -ne [IO.Path]::GetFullPath($target)) {
                Copy-Item -LiteralPath $source -Destination $target -Force -ErrorAction Stop
            }
            $pending.Enqueue($target)
        }
    }
}
