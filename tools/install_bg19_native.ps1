# BG-19 hardware trial: install BOTH experimental GAME loader + native USER PRX.
# The original verified BG-18 GAME/USER PRXs are pinned to the first
# confirmed backup, not to the newest (possibly already BG-19) snapshot.
# Exit PSP GAME, stop the PC bridge and connect PSP USB as E: first.
$ErrorActionPreference = "Stop"
$root = "D:\Projects\PSPotify-ME"
$device = "E:\SEPLUGINS\pspotify_bg"
$gameSource = Join-Path $root "background\pspotify_bg.prx"
$userSource = Join-Path $root "background\native_worker\pspotify_bg_net.prx"
$gameDest = Join-Path $device "pspotify_bg.prx"
$userDest = Join-Path $device "pspotify_bg_net.prx"
$manifest = Join-Path $root "bg19_backup_latest.txt"
# Confirmed during first BG-19 installation/rollback on 1 Dec 2026.
$knownGood = Join-Path $root "bg19-backups\20261201_001633"

foreach ($name in @("pspotify_bg.prx","pspotify_bg_net.prx")) {
    if (!(Test-Path (Join-Path $knownGood $name))) {
        throw "Verified BG-18 baseline missing: $knownGood\$name. Nothing changed."
    }
    if (!(Test-Path (Join-Path $device $name))) {
        throw "PSP USB/installed PRX unavailable: $device\$name. Nothing changed."
    }
}
foreach ($src in @($gameSource, $userSource)) {
    if (!(Test-Path $src)) { throw "Built BG-19 PRX missing: $src. Nothing changed." }
}
# Never install an old GAME PRX after changing ANY of the display,
# controller, audio, pause, stream or module-loader sources. Checking only
# bg_user_loader.c missed menu crash fixes in bg_overlay.c and pspotify_bg.c.
$gameSourceTime = (Get-Item $gameSource).LastWriteTimeUtc
$gameInputs = Get-ChildItem -LiteralPath (Join-Path $root "background") -File |
    Where-Object { $_.Extension -in @(".c", ".h", ".S") }
$staleGameInputs = @($gameInputs | Where-Object {
    $_.LastWriteTimeUtc -gt $gameSourceTime
})
if ($staleGameInputs.Count -gt 0) {
    $names = ($staleGameInputs | Select-Object -ExpandProperty Name) -join ", "
    throw "GAME PRX is older than source: $names. Run .\tools\build_bg19_game.ps1 first."
}
if (!(Test-Path (Join-Path $device "net-loader.txt"))) {
    throw "PSP flag directory incomplete. Nothing changed."
}

$stamp = Get-Date -Format "yyyyMMdd_HHmmss"
$backup = Join-Path $root "bg19-backups\$stamp"
New-Item -ItemType Directory -Path $backup -Force | Out-Null
$flags = @(
    "net-loader.txt", "net-worker-enable.txt", "stream-mode.txt",
    "stream-live.txt", "stream-demo.txt", "native-mode.txt",
    "http-probe.txt", "pause-game.txt", "enabled.txt",
    "user-loader.txt", "net-probe.txt", "overlay-poll-only.txt"
)
# Snapshot the CURRENT PSP state for transaction rollback; never mistake
# this new snapshot for the pristine BG-18 baseline.
foreach ($name in $flags + @("pspotify_bg_net.prx", "pspotify_bg.prx")) {
    $old = Join-Path $device $name
    if (Test-Path $old) {
        Copy-Item -LiteralPath $old -Destination (Join-Path $backup $name) -ErrorAction Stop
    }
}

try {
    Copy-Item -LiteralPath $gameSource -Destination $gameDest -Force -ErrorAction Stop
    if ((Get-FileHash $gameSource -Algorithm SHA256).Hash -ne
        (Get-FileHash $gameDest -Algorithm SHA256).Hash) { throw "GAME PRX checksum mismatch" }

    Copy-Item -LiteralPath $userSource -Destination $userDest -Force -ErrorAction Stop
    if ((Get-FileHash $userSource -Algorithm SHA256).Hash -ne
        (Get-FileHash $userDest -Algorithm SHA256).Hash) { throw "USER PRX checksum mismatch" }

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
    # Transaction rollback restores what was installed before this attempt.
    foreach ($name in @("pspotify_bg.prx", "pspotify_bg_net.prx") + $flags) {
        $prior = Join-Path $backup $name
        $target = Join-Path $device $name
        if (Test-Path $prior) {
            Copy-Item -LiteralPath $prior -Destination $target -Force -ErrorAction Stop
        }
        elseif (($flags -contains $name) -and (Test-Path $target)) {
            Remove-Item -LiteralPath $target -Force -ErrorAction Stop
        }
    }
    throw "BG-19 copy/config failed; previous installed state restored: $_"
}
$backup | Set-Content -Path $manifest -Encoding UTF8
Write-Host "BG-19 GAME loader (32 KiB start stack) and native USER PRX installed." -ForegroundColor Green
Write-Host "Prior device snapshot: $backup"
Write-Host "Verified BG-18 recovery baseline: $knownGood"
Write-Host "PSPotify standalone EBOOT/spotify.cfg left untouched."
Write-Host "This is NOT yet a PSP hardware runtime success." -ForegroundColor Yellow
