# BG-19: restore the immediately PREVIOUS installed GAME + USER pair.
# This is for a failed experimental menu/performance build while the
# user's previous BG-19 Spotify-audio build was functioning.
# Exit the GAME, connect PSP USB as E:, then run this script.
# It never reads or writes PSPotify EBOOT or spotify.cfg.
$ErrorActionPreference = "Stop"

$root = "D:\Projects\PSPotify-ME"
$device = "E:\SEPLUGINS\pspotify_bg"
$manifest = Join-Path $root "bg19_backup_latest.txt"

if (!(Test-Path -LiteralPath $manifest)) {
    throw "Previous BG-19 installation snapshot pointer missing."
}
if (!(Test-Path -LiteralPath $device)) {
    throw "PSP USB path missing: $device"
}
$backup = (Get-Content -LiteralPath $manifest -Raw).Trim()
$backupRoot = Join-Path $root "bg19-backups"
$fullBackup = [System.IO.Path]::GetFullPath($backup)
$fullRoot = [System.IO.Path]::GetFullPath($backupRoot).TrimEnd('\') + '\'
if (!$fullBackup.StartsWith($fullRoot, [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "Refusing restore from path outside BG-19 backups: $fullBackup"
}
$files = @("pspotify_bg.prx", "pspotify_bg_net.prx")
foreach ($name in $files) {
    if (!(Test-Path -LiteralPath (Join-Path $fullBackup $name))) {
        throw "Previous $name missing at $fullBackup. Nothing copied."
    }
}
$flags = @(
    "net-loader.txt", "net-worker-enable.txt", "stream-mode.txt",
    "stream-live.txt", "stream-demo.txt", "native-mode.txt",
    "http-probe.txt", "pause-game.txt", "enabled.txt",
    "user-loader.txt", "net-probe.txt", "overlay-poll-only.txt"
)

foreach ($name in $files) {
    $source = Join-Path $fullBackup $name
    $target = Join-Path $device $name
    Copy-Item -LiteralPath $source -Destination $target -Force -ErrorAction Stop
    if ((Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash -ne
        (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash) {
        throw "Rollback SHA-256 verification failed for $name"
    }
}
foreach ($name in $flags) {
    $source = Join-Path $fullBackup $name
    $target = Join-Path $device $name
    if (Test-Path -LiteralPath $source) {
        Copy-Item -LiteralPath $source -Destination $target -Force -ErrorAction Stop
    }
    elseif (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Force -ErrorAction Stop
    }
}
Write-Host "Previous BG-19 GAME/USER pair and flags restored." -ForegroundColor Green
Write-Host "Snapshot: $fullBackup"
Write-Host "PSPotify standalone EBOOT and Spotify credentials were not modified."
