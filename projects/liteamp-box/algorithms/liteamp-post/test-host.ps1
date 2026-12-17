$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../../../..')).Path
$compiler = Join-Path $root 'ResonaLab/host-toolchain/bin/clang++.exe'
$sdk = Join-Path $root 'ResonaLab/sdk/include'
$out = Join-Path $PSScriptRoot 'build/host-test.exe'
New-Item -ItemType Directory -Force (Split-Path $out -Parent) | Out-Null
& $compiler -std=c++17 -I $sdk (Join-Path $PSScriptRoot 'tests/host.cpp') -o $out
if ($LASTEXITCODE -ne 0) { throw "Compile failed ($LASTEXITCODE)" }
& $out
if ($LASTEXITCODE -ne 0) { throw "Host test failed ($LASTEXITCODE)" }
