param([ValidateSet('Deploy','Inspect','Measure','Verify','ProbeNam','ProbeNoCab')][string]$Action = 'Deploy',
      [ValidateRange(1, 60)][int]$Samples = 1)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$project = Join-Path $root 'projects/liteamp-box'
$build = Join-Path $project 'build'
$pre = Join-Path $project 'algorithms/liteamp-pre/build/org-nslab-liteamp-box-fx-pre.rpk'
$post = Join-Path $project 'algorithms/liteamp-post/build/org-nslab-liteamp-box-fx-post.rpk'
$cli = Join-Path $root 'ResonaLab/resona-lab.exe'

function Invoke-Lab([string[]]$Arguments) {
    & $cli @Arguments
    if ($LASTEXITCODE -ne 0) { throw "resona-lab $($Arguments[0..1] -join ' ') failed ($LASTEXITCODE)" }
}

function Request-Json($Fields) { $Fields | ConvertTo-Json -Depth 12 -Compress }
function Cli-Json($Fields) {
    $j = Request-Json $Fields
    if ($PSVersionTable.PSVersion.Major -lt 7) { return $j.Replace('"', '\"') }
    return $j
}

function Get-PackCrc32($Path) {
    [uint32]$crc = 0xffffffffL
    foreach ($byte in [IO.File]::ReadAllBytes($Path)) {
        $crc = $crc -bxor [uint32]$byte
        for ($bit = 0; $bit -lt 8; $bit++) {
            if ($crc -band 1) { $crc = ($crc -shr 1) -bxor [uint32]0xedb88320L }
            else { $crc = $crc -shr 1 }
        }
    }
    return ($crc -bxor [uint32]0xffffffffL)
}

function Stage-LiteAmpPack($Preset, $Path, $Run, $Record) {
    $crc = Get-PackCrc32 $Path
    $status = Invoke-Lab @('presets','status') | ConvertFrom-Json
    if ($status.unit -ne $bank.unit) { throw 'プリセットバンクの接続先が変わりました。' }
    $saved = Get-Content -LiteralPath (Join-Path $Run 'presets-before.json') -Raw | ConvertFrom-Json
    $source = $saved.presets[$Preset - 1].effects[0].source
    if ($status.bank_crc32 -ne $bank.bank_crc32 -or $source.kind -ne 'rpk' -or $source.crc32 -ne $crc) {
        $staged = Invoke-Lab @('presets','edit','--request',(Cli-Json @{preset = $Preset; expected_crc32 = $status.bank_crc32;
            edit = 'effect'; effect = 0; path = $Path.Replace('\','/')})) | ConvertFrom-Json
        $staged | ConvertTo-Json -Depth 12 | Set-Content -Encoding utf8 (Join-Path $Run $Record)
        $source = $staged.snapshot.effects[0].source
    } else {
        @{snapshot = @{effects = @(@{source = $source})}} | ConvertTo-Json -Depth 12 |
            Set-Content -Encoding utf8 (Join-Path $Run $Record)
    }
    if ($source.kind -ne 'rpk' -or $source.crc32 -ne $crc) { throw "プリセット $Preset の RPK を確認できません。" }
}

function Get-Identity {
    (Invoke-Lab @('app','status') | ConvertFrom-Json).identity
}

function Wait-DevicePackage($Unit, $Crc32) {
    for ($attempt = 0; $attempt -lt 25; $attempt++) {
        Start-Sleep -Milliseconds 700
        $response = & $cli app status 2>$null
        if ($LASTEXITCODE -ne 0) { continue }
        $candidate = ($response | ConvertFrom-Json).identity
        if ($candidate.install.unit -eq $Unit -and $candidate.install.package_crc32 -eq $Crc32 -and
            $candidate.install.stable) { return $candidate }
    }
    throw "実機でパッケージ CRC32 $Crc32 の起動を確認できません。"
}

function Save-Presets($Path) {
    Invoke-Lab @('presets','backup','--request',(Cli-Json @{path = $Path.Replace('\','/')}))
}

function Get-NamState {
    $graph = Invoke-Lab @('app','effects') | ConvertFrom-Json
    [pscustomobject]@{
        Graph = $graph.status
        Nam = @($graph.effects | Where-Object { $_.kind -eq 1 -and $_.engine -eq 4 })
        Effects = $graph.effects
    }
}

function Confirm-Deployment($Run) {
    $plan = Get-Content -LiteralPath (Join-Path $Run 'install-plan.json') -Raw | ConvertFrom-Json
    $installed = Get-Identity
    if ($installed.install.unit -ne $plan.device.install.unit -or $installed.install.package_crc32 -ne $plan.crc32 -or
        !$installed.install.stable) { throw "更新後の App が計画と一致しません。退避先 $Run" }
    $installed | ConvertTo-Json -Depth 12 | Set-Content -Encoding utf8 (Join-Path $Run 'app-after.json')
    $graph = Get-NamState
    $graph | ConvertTo-Json -Depth 12 | Set-Content -Encoding utf8 (Join-Path $Run 'effects-after.json')
    if (!$graph.Graph.active -or $graph.Graph.faults -or $graph.Nam.Count -lt 1) {
        throw "更新後の音声グラフが正常ではありません。退避先 $Run"
    }
    $installedPre = @($graph.Effects | Where-Object { $_.id -eq 'org.nslab.liteamp-box.fx.pre' })
    $prePlan = Get-Content -LiteralPath (Join-Path $Run 'pre-install.json') -Raw | ConvertFrom-Json
    $preEntry = $prePlan.snapshot.effects[0].source.id
    if ($installedPre.Count -lt 2 -or @($installedPre | Where-Object entry -ne $preEntry).Count) {
        throw "音声グラフ内の Pre が更新した RPK と一致しません。退避先 $Run"
    }
    $postPlan = Get-Content -LiteralPath (Join-Path $Run 'post-install.json') -Raw | ConvertFrom-Json
    $postEntry = $postPlan.snapshot.effects[0].source.id
    $installedPost = @($graph.Effects | Where-Object { $_.id -eq 'org.nslab.liteamp-box.fx.post' })
    if ($installedPost.Count -lt 1 -or @($installedPost | Where-Object {
        $_.entry -ne $postEntry -or $_.version -ne '1.3.0' -or $_.param_count -lt 18
    }).Count) {
        throw "音声グラフ内の Post 1.3.0 が更新した RPK と一致しません。退避先 $Run"
    }

    $before = Join-Path $Run 'presets-before.json'
    $after = Join-Path $Run 'presets-after.json'
    if (Test-Path -LiteralPath $after) {
        $after = Join-Path $Run ('presets-after-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff') + '.json')
    }
    Save-Presets $after
    $oldPresets = (Get-Content -LiteralPath $before -Raw | ConvertFrom-Json).presets
    $newPresets = (Get-Content -LiteralPath $after -Raw | ConvertFrom-Json).presets
    if ($oldPresets.Count -ne 50 -or $newPresets.Count -ne 50) { throw "比較対象の件数が違います。退避先 $Run" }
    for ($index = 0; $index -lt 50; $index++) {
        if ($index -in 48,49) { continue }
        if ((Request-Json $oldPresets[$index]) -cne (Request-Json $newPresets[$index])) {
            throw "プリセット $($index+1) の内容が変更されています。退避先 $Run"
        }
    }
    $installed | ConvertTo-Json -Depth 8
    $graph | ConvertTo-Json -Depth 8
    Invoke-Lab @('chain','status')
    Write-Output "更新対象外のプリセット48件を照合しました。実機記録: $Run"
}

if ($Action -eq 'Inspect') {
    Invoke-Lab @('devices')
    Get-Identity | ConvertTo-Json -Depth 8
    $pool = Invoke-Lab @('storage','view') | ConvertFrom-Json
    $pool.items | Where-Object { $_.name -match '^LiteAmp' } | Select-Object id,name,crc32,used_by
    exit
}

if ($Action -eq 'Measure') {
    Get-Identity | ConvertTo-Json -Depth 8
    for ($sample = 0; $sample -lt $Samples; $sample++) {
        Get-NamState | ConvertTo-Json -Depth 8
        if ($sample -lt $Samples - 1) { Start-Sleep -Milliseconds 500 }
    }
    Invoke-Lab @('chain','status')
    exit
}

if ($Action -eq 'Verify') {
    $latestRun = Get-ChildItem -LiteralPath $build -Directory -Filter 'device-deploy-*' |
        Sort-Object Name -Descending | Select-Object -First 1
    if (!$latestRun) { throw '導入記録がありません。' }
    Confirm-Deployment $latestRun.FullName
    exit
}

if ($Action -in 'ProbeNam','ProbeNoCab') {
    $latestRun = Get-ChildItem -LiteralPath $build -Directory -Filter 'device-deploy-*' |
        Sort-Object Name -Descending | Select-Object -First 1
    if (!$latestRun) { throw '元の LiteAmp を復元するための導入記録がありません。' }
    $restore = Get-Content -LiteralPath (Join-Path $latestRun.FullName 'install-plan.json') -Raw | ConvertFrom-Json
    $original = Get-Identity
    if ($restore.device.install.unit -ne $original.install.unit -or $restore.crc32 -ne $original.install.package_crc32 -or
        !(Test-Path -LiteralPath $restore.build.path -PathType Leaf)) { throw '実行中の LiteAmp と復元用 RPK が一致しません。' }

    $noCab = $Action -eq 'ProbeNoCab'
    $probe = Join-Path $build $(if ($noCab) { 'no-cab-device-probe' } else { 'dual-nam-device-probe' })
    New-Item -ItemType Directory -Force -Path $probe | Out-Null
    Copy-Item (Join-Path $project 'resona.sdk.lock') $probe
    # Use the same App identity to preserve LiteAmp's app-local settings across both installs.
    if ($noCab) {
        Copy-Item (Join-Path $project 'src/*.h') -Destination $probe
        $source = (Get-Content (Join-Path $project 'src/app.cpp') -Raw) -replace "`r`n", "`n"
        $cabCreate = '(?ms)^    if \(s->store\.cab < kCabOff\) \{\n        const uint8_t want_cab = .*?\n    \}\n'
        if ([regex]::Matches($source, $cabCreate).Count -ne 1) { throw 'Cab の生成箇所を特定できません。' }
        $source = $source -replace $cabCreate, ''
        $source = $source -replace '(?ms)^static void init_flat_cab\(.*?^\}\n\n', ''
        $source = $source -replace '(?m)^    resona_effect_handle h_cab;\n|^    uint8_t loaded_cab;\n|^    s->loaded_cab = 0xFFu;\n', ''
        $source = $source -replace '(?m)^    const bool use_cab = .*;\n', ''
        $source = $source -replace '(?m)^    const uint32_t post_stage = .*;', '    const uint32_t post_stage = s->h_post;'
        $source = $source -replace '(?m)^    if \(wire_amp && use_cab\) \{\n(?:[^\n]*\n){2}    \}\n', ''
        $source = $source -replace '(?m)^    if \(use_cab && \(wire_amp \|\| keep_cab\)\) \{\n[^\n]*\n    \}\n', ''
        $source = $source -replace '(?m)^        if \(wire_amp && s->h_cab && !use_cab\) .*;\n', ''
        $source = $source -replace '(?m)^    const bool replace_cab = .*\n[^\n]*\n', ''
        $source = $source.Replace('const bool need_unwire = replace_cab ||', 'const bool need_unwire = force_recreate ||')
        $source = $source.Replace(', bool keep_cab = false', '').Replace('commit_routes(s, false, !replace_cab)', 'commit_routes(s, false)')
        $source = $source -replace '(?m)^        if \(s->h_cab\) .*\n', ''
        $source = $source.Replace('    validate_store(s->store);', "    validate_store(s->store);`n    s->store.cab = kCabOff;")
        $source = $source.Replace('    if (!ev) return;', "    if (!ev) return;`n    if (ev->kind == RESONA_APP_EV_INPUT || ev->kind == RESONA_APP_EV_MIDI) return;")
        $source = $source.Replace('static const resona_platform *P = nullptr;', "static int no_cab_result = RESONA_ERR_STATE;`nstatic uint32_t no_cab_report_ms;`nstatic const resona_platform *P = nullptr;")
        $create = 's->h_standby_nam = g_fx.factory(RESONA_ENGINE_NAM, s->nam_entry_ids[want], 0u);'
        if (!$source.Contains($create) -or $source -match 'RESONA_ENGINE_CAB|\bh_cab\b|\buse_cab\b|\bkeep_cab\b|\bloaded_cab\b') {
            throw 'Cab 経路の除去または NAM 診断の追加を検証できません。'
        }
        $source = $source.Replace($create, "$create`n    no_cab_result = g_fx.error();")
        $report = @'
    if (s->now_ms - no_cab_report_ms >= 1000u) {
        no_cab_report_ms = s->now_ms;
        char message[80];
        snprintf(message, sizeof(message), "NO_CAB standby_rc=%d nam_count=%u",
                 no_cab_result, (unsigned)(!!s->h_nam + !!s->h_standby_nam));
        P->log(message);
    }
'@
        $source = $source.Replace('    s->now_ms += ms;', "    s->now_ms += ms;`n$report")
        $probeName = 'LiteAmp'
        $pattern = 'NO_CAB'
    } else {
        $source = Get-Content (Join-Path $project 'tests/dual_nam_probe.cpp') -Raw
        $source = $source.Replace('"org.nslab.dual-nam-probe", "Dual NAM Probe", "1.0.0"', '"org.nslab.liteamp-box", "Dual NAM Probe", "1.2.0"')
        $probeName = 'Dual NAM Probe'
        $pattern = 'DUAL_NAM'
    }
    $source | Set-Content -Encoding utf8 (Join-Path $probe 'main.cpp')
    @{name = $probeName; id = 'org.nslab.liteamp-box'; version = '1.2.0'; api = 1;
      kind = 'app'; sources = @('main.cpp')} | ConvertTo-Json | Set-Content -Encoding utf8 (Join-Path $probe 'resona.project.json')

    $oldAppData = $env:APPDATA
    $oldLocalAppData = $env:LOCALAPPDATA
    $oldCache = $env:RESONA_LAB_SDK_CACHE
    try {
        $env:APPDATA = Join-Path $probe 'profile'
        $env:LOCALAPPDATA = $env:APPDATA
        $env:RESONA_LAB_SDK_CACHE = Join-Path $build 'deploy-sdk-cache'
        New-Item -ItemType Directory -Path $env:APPDATA -Force | Out-Null
        Invoke-Lab @('trust','allow',$probe,'--acknowledge-native-code') | Out-Null
        $plan = Invoke-Lab @('app','prepare-install',$probe) | ConvertFrom-Json
    } finally {
        $env:APPDATA = $oldAppData
        $env:LOCALAPPDATA = $oldLocalAppData
        $env:RESONA_LAB_SDK_CACHE = $oldCache
    }
    if ($plan.device.install.unit -ne $original.install.unit -or $plan.crc32 -eq $restore.crc32) {
        throw '診断アプリまたは接続ユニットの確認に失敗しました。'
    }
    $serialWasOn = (Invoke-Lab @('serial','status')) -match '\bon\b'
    $unit = "$($original.install.unit)"
    if ($noCab) {
        Get-NamState | ConvertTo-Json -Depth 8 | Set-Content -Encoding utf8 (Join-Path $latestRun.FullName 'cab-on-graph.json')
        Invoke-Lab @('chain','status') | Tee-Object -FilePath (Join-Path $latestRun.FullName 'cab-on-memory.txt')
    }
    try {
        Invoke-Lab @('app','install-checked','--crc32',"$($plan.crc32)",'--unit',$unit,$plan.build.path)
        Wait-DevicePackage $unit $plan.crc32 | Out-Null
        if (!$serialWasOn) { Invoke-Lab @('serial','on') }
        $log = Join-Path $latestRun.FullName "$Action-$(Get-Date -Format 'yyyyMMdd-HHmmss').log"
        Invoke-Lab @('serial','monitor','--seconds','5','--output',$log)
        $result = Get-Content -LiteralPath $log | Select-String $pattern | ForEach-Object Line
        if (!$result) { throw '診断 App からの測定値を取得できません。' }
        $result | Select-Object -Unique
        $graph = Get-NamState
        $graph | ConvertTo-Json -Depth 8
        if ($noCab) {
            if (!$graph.Graph.active -or @($graph.Effects | Where-Object { $_.kind -eq 1 -and $_.engine -eq 5 }).Count) {
                throw 'Cab を含まない音声グラフを実機で確認できません。'
            }
            $graph | ConvertTo-Json -Depth 8 | Set-Content -Encoding utf8 (Join-Path $latestRun.FullName 'cab-free-graph.json')
            Invoke-Lab @('chain','status') | Tee-Object -FilePath (Join-Path $latestRun.FullName 'cab-free-memory.txt')
        } else {
            if (!$graph.Graph.active -or @($graph.Effects | Where-Object { $_.kind -ne 1 -or $_.engine -ne 4 }).Count) {
                throw 'NAM だけの診断グラフを実機で確認できません。'
            }
            $record = [IO.Path]::GetFileNameWithoutExtension($log)
            $graph | ConvertTo-Json -Depth 8 | Set-Content -Encoding utf8 (Join-Path $latestRun.FullName "$record-graph.json")
            Invoke-Lab @('chain','status') | Tee-Object -FilePath (Join-Path $latestRun.FullName "$record-memory.txt")
        }
    } finally {
        try {
            if (!$serialWasOn) { Invoke-Lab @('serial','off') }
        } finally {
            Invoke-Lab @('app','install-checked','--crc32',"$($restore.crc32)",'--unit',$unit,$restore.build.path)
            Wait-DevicePackage $unit $restore.crc32 | ConvertTo-Json -Depth 8
        }
    }
    exit
}

$previousCache = $env:RESONA_LAB_SDK_CACHE
try {
    $env:RESONA_LAB_SDK_CACHE = Join-Path $build 'deploy-sdk-cache'
    & (Join-Path $project 'tests/verify-channel-switch.ps1') -BuildPackages
    $identity = Get-Identity
    $bank = Invoke-Lab @('presets','status') | ConvertFrom-Json
    $view = Invoke-Lab @('presets','view') | ConvertFrom-Json
    if ($identity.install.unit -ne $bank.unit) { throw 'App とプリセットバンクが異なるユニットを参照しています。' }
    if ($view.presets[48].name -ne 'LiteAmp Pre' -or $view.presets[49].name -ne 'LiteAmp Post') {
        throw 'プリセット49／50で既存の LiteAmp Pre／Post を確認できません。'
    }
    $plan = Invoke-Lab @('app','prepare-install',$project) | ConvertFrom-Json
    if ($plan.device.install.unit -ne $bank.unit -or $plan.build.meta.id -ne 'org.nslab.liteamp-box') {
        throw 'インストール先または Box App パッケージを確認できません。'
    }

    $run = Join-Path $build ('device-deploy-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
    New-Item -ItemType Directory -Path $run | Out-Null
    $before = Join-Path $run 'presets-before.json'
    $identity | ConvertTo-Json -Depth 12 | Set-Content -Encoding utf8 (Join-Path $run 'app-before.json')
    $plan | ConvertTo-Json -Depth 12 | Set-Content -Encoding utf8 (Join-Path $run 'install-plan.json')
    Save-Presets $before

    # Keep previous packs in storage for rollback. Refresh the bank CRC before each edit.
    Stage-LiteAmpPack 49 $pre $run 'pre-install.json'
    Stage-LiteAmpPack 50 $post $run 'post-install.json'
    Invoke-Lab @('app','install-checked','--crc32',"$($plan.crc32)",'--unit',"$($bank.unit)",$plan.build.path)

    Wait-DevicePackage $bank.unit $plan.crc32 | Out-Null
    Confirm-Deployment $run
} finally {
    $env:RESONA_LAB_SDK_CACHE = $previousCache
}
