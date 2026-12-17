# LiteAmp Web ユーティリティを起動する（http://localhost:8765/）
# Chrome の Web MIDI API / Web Bluetooth API は localhost 配信が必須のためローカル HTTP サーバで開く。
param(
    [int]$Port = 8765,
    [switch]$Demo,
    [switch]$NoBrowser
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$web  = Join-Path $root 'web'
$url  = "http://localhost:$Port/" + $(if ($Demo) { '?demo=1' } else { '' })

$mime = @{
    '.html' = 'text/html; charset=utf-8'
    '.css'  = 'text/css; charset=utf-8'
    '.js'   = 'application/javascript; charset=utf-8'
    '.json' = 'application/json; charset=utf-8'
    '.png'  = 'image/png'
    '.svg'  = 'image/svg+xml'
}

$listener = New-Object System.Net.HttpListener
$listener.Prefixes.Add("http://localhost:$Port/")
$listener.Start()
Write-Host "LiteAmp Utility 配信中: $url  (終了するには Ctrl+C)"
if (-not $NoBrowser) { Start-Process $url }

try {
    while ($listener.IsListening) {
        $ctx = $listener.GetContext()
        $rel = $ctx.Request.Url.LocalPath.TrimStart('/')
        if ([string]::IsNullOrEmpty($rel)) { $rel = 'index.html' }
        $path = [System.IO.Path]::GetFullPath((Join-Path $web $rel))
        if (-not $path.StartsWith($web) -or -not (Test-Path -LiteralPath $path -PathType Leaf)) {
            $ctx.Response.StatusCode = 404
            $ctx.Response.Close()
            continue
        }
        $ext = [System.IO.Path]::GetExtension($path).ToLowerInvariant()
        $ctx.Response.ContentType = if ($mime.ContainsKey($ext)) { $mime[$ext] } else { 'application/octet-stream' }
        $bytes = [System.IO.File]::ReadAllBytes($path)
        $ctx.Response.ContentLength64 = $bytes.Length
        $ctx.Response.OutputStream.Write($bytes, 0, $bytes.Length)
        $ctx.Response.Close()
    }
} finally {
    $listener.Stop()
}
