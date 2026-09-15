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
try {
    foreach ($name in @('app.exe', 'ZXing.dll', 'QXlsxQt5.dll', 'Private.dll', 'unused.dll')) {
        Set-Content -LiteralPath (Join-Path $source $name) -Value $name
    }
    Set-Content -LiteralPath (Join-Path $system 'kernel32.dll') -Value 'system'
    Set-Content -LiteralPath (Join-Path $system 'vcruntime140.dll') -Value 'VC runtime'
    $script:dumpbinStatus = 0
    $script:imports = @{
        'app.exe' = @('ZXing.dll', 'QXlsxQt5.dll', 'kernel32.dll', 'api-ms-win-crt-runtime-l1-1-0.dll')
        'ZXing.dll' = @('Private.dll')
        'QXlsxQt5.dll' = @('Private.dll', 'vcruntime140.dll')
        'Private.dll' = @('ZXing.dll')
    }
    Invoke-Collection
    foreach ($name in @('ZXing.dll', 'QXlsxQt5.dll', 'Private.dll', 'vcruntime140.dll')) {
        Assert-True (Test-Path -LiteralPath (Join-Path $destination $name)) "Not copied: $name"
    }
    Assert-True ((Get-Content -LiteralPath (Join-Path $destination 'QXlsxQt5.dll')) -eq 'QXlsxQt5.dll') 'Wrong QXlsx content'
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

    $script:imports['app.exe'] = @('unused.dll')
    function Copy-Item { throw 'Simulated copy failure' }
    Expect-Failure 'Simulated copy failure'
    Write-Host 'PASS: copy failure stops packaging'
} finally {
    # Only delete the unique temporary test directory after checking its parent.
    $resolvedRoot = [IO.Path]::GetFullPath($testRoot)
    $tempParent = [IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\', '/')
    if ((Split-Path -Parent $resolvedRoot) -eq $tempParent -and
        (Split-Path -Leaf $resolvedRoot) -like 'pmg_dependencies_*') {
        Remove-Item -LiteralPath $resolvedRoot -Recurse -Force
    }
}
