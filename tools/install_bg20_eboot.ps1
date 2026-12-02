# BG-20: transactional install of the experimental XMB playlist EBOOT.
# This installer does NOT edit or copy spotify.cfg or settings.ini.
# Exit the PSPotify EBOOT and all games, then connect PSP USB as E:.
$ErrorActionPreference = "Stop"
$root = "D:\Projects\PSPotify-ME"
$src = Join-Path $root "build-bg20\EBOOT.PBP"
$dir = "E:\PSP\GAME\CAT_Araclar\PSPOTIFY"
$dst = Join-Path $dir "EBOOT.PBP"

if (!(Test-Path -LiteralPath $src) -or !(Test-Path -LiteralPath $dst)) {
    throw "Experimental EBOOT or installed PSP EBOOT missing. Nothing changed."
}
if (!(Test-Path -LiteralPath (Join-Path $dir "spotify.cfg"))) {
    throw "Paired Spotify config not found at expected PSPotify location. Nothing changed."
}
if ((Get-Item -LiteralPath $src).Length -lt 100000) {
    throw "BG-20 EBOOT unexpectedly small. Nothing changed."
}

$stamp = Get-Date -Format "yyyyMMdd_HHmmss"
$backup = Join-Path $root "bg20-eboot-backups\$stamp"
New-Item -ItemType Directory -Force -Path $backup | Out-Null
Copy-Item -LiteralPath $dst -Destination (Join-Path $backup "EBOOT.PBP") -ErrorAction Stop
try {
    Copy-Item -LiteralPath $src -Destination $dst -Force -ErrorAction Stop
    if ((Get-FileHash -LiteralPath $src -Algorithm SHA256).Hash -ne
        (Get-FileHash -LiteralPath $dst -Algorithm SHA256).Hash) {
        throw "BG-20 EBOOT checksum mismatch."
    }
} catch {
    Copy-Item -LiteralPath (Join-Path $backup "EBOOT.PBP") -Destination $dst -Force
    throw "BG-20 install failed; original EBOOT restored. Details: $_"
}
$backup | Set-Content -LiteralPath (Join-Path $root "bg20_eboot_backup_latest.txt") -Encoding UTF8
Write-Host "Experimental BG-20 EBOOT installed with SHA-256 verification." -ForegroundColor Green
Write-Host "Previous EBOOT: $backup"
Write-Host "spotify.cfg and settings.ini preserved. GAME/USER PRX installation unchanged."
