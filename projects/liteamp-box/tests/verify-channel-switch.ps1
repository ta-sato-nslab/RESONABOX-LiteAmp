param([switch]$BuildPackages)

$ErrorActionPreference = 'Stop'
$project = Split-Path $PSScriptRoot -Parent
$root = Split-Path (Split-Path $project -Parent) -Parent
$lab = Join-Path $root 'ResonaLab'
$build = Join-Path $project 'build'
New-Item -ItemType Directory -Force -Path $build | Out-Null
$compiler = Join-Path $lab 'host-toolchain/bin/clang++.exe'
$test = Join-Path $build 'channel_switch_test.exe'
& $compiler -std=c++17 -O2 -static -I (Join-Path $lab 'sdk/include') (Join-Path $PSScriptRoot 'channel_switch_test.cpp') -o $test
if ($LASTEXITCODE -ne 0) { throw 'Channel switch test compilation failed.' }
& $test
if ($LASTEXITCODE -ne 0) { throw 'Channel switch test failed.' }

if ($BuildPackages) {
    $cli = Join-Path $lab 'resona-lab.exe'
    $pre = Join-Path $root 'projects/liteamp-pre'
    $post = Join-Path $root 'projects/liteamp-post'
    $previousCache = $env:RESONA_LAB_SDK_CACHE
    try {
        $env:RESONA_LAB_SDK_CACHE = Join-Path $build 'tuner-sdk-cache'
        & (Join-Path $pre 'tests/verify.ps1')
        & $cli pack build $pre
        if ($LASTEXITCODE -ne 0) { throw 'LiteAmp Pre package build failed.' }
        & (Join-Path $post 'test-host.ps1')
        & $cli check $post
        if ($LASTEXITCODE -ne 0) { throw 'LiteAmp Post SDK checks failed.' }
        $postPack = Join-Path $post 'build/org-nslab-liteamp-post.rpk'
        if (Test-Path -LiteralPath $postPack -PathType Leaf) {
            $oldInfo = & $cli pack info $postPack
            if ($LASTEXITCODE -eq 0 -and ($oldInfo -join "`n") -match 'LiteAmp Post (1\.0\.0|1\.1\.[0-2]) \(org\.nslab\.liteamp-post\)') {
                $rollback = Join-Path $post ('build/org-nslab-liteamp-post-' + $Matches[1] + '.rpk')
                if (!(Test-Path -LiteralPath $rollback)) { Copy-Item -LiteralPath $postPack -Destination $rollback }
            }
        }
        & $cli pack build $post
        if ($LASTEXITCODE -ne 0) { throw 'LiteAmp Post package build failed.' }
        $postInfo = & $cli pack info (Join-Path $post 'build/org-nslab-liteamp-post.rpk')
        if ($LASTEXITCODE -ne 0 -or ($postInfo -join "`n") -notmatch 'LiteAmp Post 1\.1\.3 \(org\.nslab\.liteamp-post\)') {
            throw 'LiteAmp Post 1.1.3 package verification failed.'
        }
        & $cli app build $project
        if ($LASTEXITCODE -ne 0) { throw 'LiteAmp Box App build failed.' }
        & (Join-Path $PSScriptRoot 'preview-config.ps1')
    } finally {
        $env:RESONA_LAB_SDK_CACHE = $previousCache
    }
}
