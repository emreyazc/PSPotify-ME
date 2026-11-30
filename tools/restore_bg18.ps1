# Restore backed up BG-18 USER PRX and flags after BG-19 experiment.
# Stop PSP GAME, enter USB mode (E:) before running.
$ErrorActionPreference = "Stop"
$root = "D:\Projects\PSPotify-ME"
$device = "E:\SEPLUGINS\pspotify_bg"
$manifest = Join-Path $root "bg19_backup_latest.txt"
if (!(Test-Path $manifest)) { throw "No BG-19 backup manifest on PC" }
$backup = (Get-Content -LiteralPath $manifest -Raw).Trim()
if (!(Test-Path (Join-Path $backup "pspotify_bg_net.prx"))) {
    throw "BG-18 USER backup PRX missing; refusing restore"
}
if (!(Test-Path (Join-Path $backup "pspotify_bg.prx"))) {
    throw "BG-18 GAME backup PRX missing; refusing restore"
}
if (!(Test-Path $device)) {
    throw "PSP USB directory missing (expected E:). Nothing changed."
}

$flags = @(
    "net-loader.txt", "net-worker-enable.txt", "stream-mode.txt",
    "stream-live.txt", "stream-demo.txt", "native-mode.txt",
    "http-probe.txt", "pause-game.txt", "enabled.txt",
    "user-loader.txt", "net-probe.txt"
)
# Only USER PRX was replaced by BG-19. Restore it; confirm the stored
# GAME PRX matches the original backup without modifying the GAME copy.
$oldGame = Join-Path $backup "pspotify_bg.prx"
$game = Join-Path $device "pspotify_bg.prx"
if (!(Test-Path $game) -or
    (Get-FileHash $game -Algorithm SHA256).Hash -ne (Get-FileHash $oldGame -Algorithm SHA256).Hash) {
    throw "GAME PRX changed after backup; do not blindly overwrite it"
}

$oldUser = Join-Path $backup "pspotify_bg_net.prx"
$user = Join-Path $device "pspotify_bg_net.prx"
Copy-Item -LiteralPath $oldUser -Destination $user -Force -ErrorAction Stop
if ((Get-FileHash $oldUser -Algorithm SHA256).Hash -ne (Get-FileHash $user -Algorithm SHA256).Hash) {
    throw "Restored USER PRX checksum mismatch"
}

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
Write-Host "BG-18 USER PRX and original flags restored from: $backup" -ForegroundColor Green
Write-Host "Game PRX and PSPotify EBOOT were not altered."
