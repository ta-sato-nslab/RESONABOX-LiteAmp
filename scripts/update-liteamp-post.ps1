# LiteAmp Post / Pre を再ビルドして Preset 49/50 を差し替え、LiteAmp Box を再インストールする。
# 旧 rpk が残ると PACK_AMBIGUOUS で Post が生成されないため、旧エントリを必ず削除する。
param([ValidateSet('post','pre')][string]$Target = 'post')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
$exe  = Join-Path $root 'ResonaLab\resona-lab.exe'
$proj = "projects\liteamp-box\algorithms\liteamp-$Target"
$preset = if ($Target -eq 'pre') { 49 } else { 50 }
$name = if ($Target -eq 'pre') { 'LiteAmp Pre' } else { 'LiteAmp Post' }
$dest = "library\rpk\custom\LiteAmp-" + (Get-Culture).TextInfo.ToTitleCase($Target) + ".rpk"

& $exe check $proj | Select-Object -Last 1
& $exe pack build $proj | Select-Object -Last 1
Copy-Item "$proj\build\org-nslab-liteamp-box-fx-$Target.rpk" $dest -Force

$unit = (& $exe storage view | Out-String | ConvertFrom-Json).unit
$crc  = (& $exe presets status | Out-String | ConvertFrom-Json).bank_crc32
$p    = (Resolve-Path $dest).Path.Replace('\','/')
$req  = '{"preset":' + $preset + ',"expected_crc32":' + $crc + ',"edit":"effect","effect":0,"path":"' + $p + '"}'
$req  = $req.Replace('"','\"')
& $exe presets edit --request $req | Out-Null

# Box App を止めて旧エントリの参照を外す
& $exe app reboot --safe | Out-Null
Start-Sleep 5
$old = (& $exe storage view | Out-String | ConvertFrom-Json).items |
    Where-Object { $_.name -eq $name -and $_.used_by.Count -eq 0 }
foreach ($o in $old) {
    $d = ('{"unit":' + $unit + ',"confirm":true,"items":[{"id":' + $o.id + ',"crc32":' + $o.crc32 + '}]}').Replace('"','\"')
    & $exe storage delete --request $d | Out-Null
    "削除: $name id=$($o.id)"
}

& $exe app install projects\liteamp-box | Select-Object -Last 1
Start-Sleep 4
& $exe chain status | Select-Object -First 4
