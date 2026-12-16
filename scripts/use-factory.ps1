# 純正ファクトリーApp(com.resona.factory)へ戻す。プリセット/モデル/IRは消えない。
# スマホ Lab Control やプリセット切替を使うときはこちら。
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$exe  = Join-Path $root 'ResonaLab\resona-lab.exe'
$plan = & $exe app prepare-factory-restore | Out-String | ConvertFrom-Json
$unit = (& $exe storage view | Out-String | ConvertFrom-Json).unit
Write-Host "ファクトリーApp v$($plan.build.meta.version) を書き込みます (unit=$unit)"
& $exe app restore-factory --crc32 $plan.crc32 --unit $unit $plan.build.path
