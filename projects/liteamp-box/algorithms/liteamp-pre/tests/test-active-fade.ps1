$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../../../../..')).Path
$compiler = Join-Path $root 'ResonaLab/host-toolchain/bin/clang++.exe'
$outputDir = Join-Path $PSScriptRoot '../build/tests'
New-Item -ItemType Directory -Force -Path $outputDir | Out-Null
$executable = Join-Path $outputDir 'active-fade-test.exe'
& $compiler -std=c++17 -O2 (Join-Path $PSScriptRoot 'active_fade.cpp') -o $executable
if ($LASTEXITCODE -ne 0) { throw 'Fade test compilation failed' }
& $executable
if ($LASTEXITCODE -ne 0) { throw 'Fade test failed' }
Write-Output 'Active fade tests passed'
$moduleExecutable = Join-Path $outputDir 'module-fader-test.exe'
$include = Join-Path $root 'ResonaLab/sdk/include'
& $compiler -std=c++17 -O2 "-I$include" (Join-Path $PSScriptRoot 'module_fader.cpp') -o $moduleExecutable
if ($LASTEXITCODE -ne 0) { throw 'Module fader test compilation failed' }
& $moduleExecutable
if ($LASTEXITCODE -ne 0) { throw 'Module fader test failed' }
Write-Output 'Module fader tests passed'
