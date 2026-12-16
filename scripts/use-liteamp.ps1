# LiteAmp Box App をインストールして起動する（2chアンプヘッド専用モード）。
# 前提: Preset 49 = LiteAmp Pre / Preset 50 = LiteAmp Post がデバイスに入っていること。
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$exe  = Join-Path $root 'ResonaLab\resona-lab.exe'
& $exe app install (Join-Path $root 'projects\liteamp-box')
Start-Sleep 4
& $exe chain status | Select-Object -First 3
