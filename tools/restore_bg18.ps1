# Restore the verified *original* BG-18 USER+GAME PRXs and flag states.
# Do not use a newer BG-19 installation snapshot as a BG-18 baseline.
# Exit PSP GAME and mount PSP USB as E: first.
$ErrorActionPreference = "Stop"
$root = "D:\Projects\PSPotify-ME"
$device = "E:\SEPLUGINS\pspotify_bg"
# The first BG-19 installation backed up the accepted BG-18 pair.
# Its original files were confirmed by a successful restore on Dec 1.
$knownGood = Join-Path $root "bg19-backups\20261201_001633"

if (!(Test-Path $device)) { throw "PSP USB directory missing (expected E:). Nothing changed." }
foreach ($name in @("pspotify_bg.prx","pspotify_bg_net.prx")) {
    if (!(Test-Path (Join-Path $knownGood $name))) {
        throw "Verified BG-18 backup missing $name in $knownGood. Nothing changed."
    }
    if (!(Test-Path (Join-Path $device $name))) {
        throw "PSP destination file missing $name; refusing incomplete rollback."
    }
}

# Restore both files; the BG-19 stack fix changed the GAME loader as well.
foreach ($name in @("pspotify_bg.prx","pspotify_bg_net.prx")) {
    $source = Join-Path $knownGood $name
    $dest = Join-Path $device $name
    Copy-Item -LiteralPath $source -Destination $dest -Force -ErrorAction Stop
    if ((Get-FileHash $source -Algorithm SHA256).Hash -ne
        (Get-FileHash $dest -Algorithm SHA256).Hash) {
        throw "Verified BG-18 PRX restore checksum mismatch ($name)"
    }
}
$flags = @(
    "net-loader.txt", "net-worker-enable.txt", "stream-mode.txt",
    "stream-live.txt", "stream-demo.txt", "native-mode.txt",
    "http-probe.txt", "pause-game.txt", "enabled.txt",
    "user-loader.txt", "net-probe.txt"
)
foreach ($name in $flags) {
    $prior = Join-Path $knownGood $name
    $target = Join-Path $device $name
    if (Test-Path $prior) {
        Copy-Item -LiteralPath $prior -Destination $target -Force -ErrorAction Stop
    }
    elseif (Test-Path $target) {
        Remove-Item -LiteralPath $target -Force -ErrorAction Stop
    }
}
Write-Host "Verified BG-18 GAME + USER PRXs and original settings restored." -ForegroundColor Green
Write-Host "Baseline: $knownGood"
Write-Host "The standalone PSPotify EBOOT and Spotify credentials were not changed."
