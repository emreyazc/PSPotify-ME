# BG-19 hardware trial: backup the accepted BG-18 files before install.
# Stop GAME and PC Spotify bridge; connect PSP USB E: before running.
# Leaves PSPotify EBOOT and spotify.cfg (credentials) untouched.
$ErrorActionPreference = "Stop"
$root = "D:\Projects\PSPotify-ME"
$device = "E:\SEPLUGINS\pspotify_bg"
$source = Join-Path $root "background\native_worker\pspotify_bg_net.prx"
$installedUser = Join-Path $device "pspotify_bg_net.prx"
$installedGame = Join-Path $device "pspotify_bg.prx"
$manifest = Join-Path $root "bg19_backup_latest.txt"

if (!(Test-Path $installedUser) -or !(Test-Path $installedGame)) {
    throw "PSP USB is not E: or BG-18 PRXs are missing. Nothing changed."
}
if (!(Test-Path $source)) {
    throw "BG-19 USER PRX missing. Build it first. Nothing changed."
}
if (!(Test-Path (Join-Path $device "net-loader.txt"))) {
    throw "PSP config folder incomplete. Nothing changed."
}
$stamp = Get-Date -Format "yyyyMMdd_HHmmss"
$backup = Join-Path $root "bg19-backups\$stamp"
New-Item -ItemType Directory -Path $backup -Force | Out-Null
$flags = @(
    "net-loader.txt", "net-worker-enable.txt", "stream-mode.txt",
    "stream-live.txt", "stream-demo.txt", "native-mode.txt",
    "http-probe.txt", "pause-game.txt", "enabled.txt",
    "user-loader.txt", "net-probe.txt"
)
foreach ($name in $flags + @("pspotify_bg_net.prx", "pspotify_bg.prx")) {
    $old = Join-Path $device $name
    if (Test-Path $old) {
        Copy-Item -LiteralPath $old -Destination (Join-Path $backup $name) -ErrorAction Stop
    }
}
$backup | Set-Content -Path $manifest -Encoding UTF8

try {
    Copy-Item -LiteralPath $source -Destination $installedUser -Force -ErrorAction Stop
    if ((Get-FileHash $source -Algorithm SHA256).Hash -ne (Get-FileHash $installedUser -Algorithm SHA256).Hash) {
        throw "USER PRX checksum mismatch"
    }
    $settings = @{
        "net-loader.txt"="1"
        "net-worker-enable.txt"="1"
        "stream-mode.txt"="1"
        "enabled.txt"="1"
        "native-mode.txt"="1"
        "stream-live.txt"="0"
        "stream-demo.txt"="0"
        "http-probe.txt"="0"
        "pause-game.txt"="0"
        "user-loader.txt"="0"
        "net-probe.txt"="0"
    }
    foreach ($name in $settings.Keys) {
        Set-Content -LiteralPath (Join-Path $device $name) -Value $settings[$name] -NoNewline -Encoding ASCII -ErrorAction Stop
    }
}
catch {
    # Restore original USER and flag states if the transaction fails.
    Copy-Item -LiteralPath (Join-Path $backup "pspotify_bg_net.prx") -Destination $installedUser -Force -ErrorAction Stop
    foreach ($name in $flags) {
        $prior = Join-Path $backup $name
        $target = Join-Path $device $name
        if (Test-Path $prior) {
            Copy-Item -LiteralPath $prior -Destination $target -Force -ErrorAction Stop
        }
        elseif (Test-Path $target) {
            Remove-Item -LiteralPath $target -Force -ErrorAction Stop
        }
    }
    throw "BG-19 setup failed. Existing BG-18 restored: $_"
}

Write-Host "BG-19 experimental USER PRX installed (not yet hardware-validated)." -ForegroundColor Green
Write-Host "BG-18 backup: $backup"
Write-Host "BG-18 GAME PRX and PSPotify EBOOT unchanged."
Write-Host "PC Spotify bridge must be stopped for native test." -ForegroundColor Yellow
