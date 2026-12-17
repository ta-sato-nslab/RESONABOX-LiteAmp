param(
    [ValidateRange(1, 3)][int]$Page = 1,
    [switch]$Eq,
    [ValidateRange(0, 9)][int]$EqDial = 0
)

$ErrorActionPreference = 'Stop'
$project = Split-Path $PSScriptRoot -Parent
$root = Split-Path (Split-Path $project -Parent) -Parent
$cli = Join-Path $root 'ResonaLab/resona-lab.exe'
$build = Join-Path $project 'build'
New-Item -ItemType Directory -Force -Path $build | Out-Null
$output = Join-Path $build $(if ($Eq) { "eq-preview-$EqDial.png" } elseif ($Page -eq 1) { 'config-preview.png' } else { "config-preview-$Page.png" })
if (Test-Path $output) { Remove-Item -LiteralPath $output }
$previousCache = $env:RESONA_LAB_SDK_CACHE
try {
    $env:RESONA_LAB_SDK_CACHE = Join-Path $build 'tuner-sdk-cache'
    $arguments = @('app', 'preview', ('"{0}"' -f $project), '--out', ('"{0}"' -f $output), '--event', 'customize:long')
    if ($Eq) {
        $arguments += @('--event', 'selector:turn:4', '--event', 'selector:click')
        if ($EqDial -gt 0) { $arguments += @('--event', ('selector:turn:{0}' -f $EqDial)) }
    } elseif ($Page -gt 1) { $arguments += @('--event', ('selector:turn:{0}' -f (($Page - 1) * 3))) }
    $process = Start-Process -FilePath $cli -ArgumentList $arguments -WindowStyle Hidden -PassThru
    if (!$process.WaitForExit(60000)) {
        $process.Kill()
        throw 'Config preview timed out after 60 seconds.'
    }
    $process.Refresh()
    if ($process.ExitCode -ne 0) { throw "Config preview failed with exit code $($process.ExitCode)." }
} finally {
    $env:RESONA_LAB_SDK_CACHE = $previousCache
}
if (!(Test-Path $output)) { throw 'Config preview did not produce a PNG.' }
$bytes = [System.IO.File]::ReadAllBytes($output)
if ($bytes.Length -lt 24 -or [System.BitConverter]::ToString($bytes, 0, 8) -ne '89-50-4E-47-0D-0A-1A-0A') { throw 'Invalid preview PNG.' }
Write-Output "Config preview: $output ($($bytes.Length) bytes)"
