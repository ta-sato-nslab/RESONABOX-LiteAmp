$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../../../../..')).Path
$project = Split-Path $PSScriptRoot -Parent
$lab = Join-Path $root 'ResonaLab/resona-lab.exe'
& (Join-Path $PSScriptRoot 'test-active-fade.ps1')
foreach ($operation in @('build', 'check')) {
    & $lab $operation $project
    if ($LASTEXITCODE -ne 0) { throw "Resona Lab $operation failed" }
}
