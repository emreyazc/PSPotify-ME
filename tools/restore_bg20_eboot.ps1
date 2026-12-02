# Restore only the prior PSPotify EBOOT; preserve paired credentials.
# Exit the EBOOT/GAME and connect PSP USB as E:.
$ErrorActionPreference = "Stop"
$root = "D:\Projects\PSPotify-ME"
$manifest = Join-Path $root "bg20_eboot_backup_latest.txt"
if (!(Test-Path -LiteralPath $manifest)) { throw "No saved BG-20 EBOOT backup pointer." }
$backup = (Get-Content -LiteralPath $manifest -Raw).Trim()
$path = [System.IO.Path]::GetFullPath($backup)
$rootDir = [System.IO.Path]::GetFullPath((Join-Path $root "bg20-eboot-backups")).TrimEnd('\') + '\'
if (!$path.StartsWith($rootDir, [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "Backup path outside BG-20 backup directory. Nothing restored."
}
$src = Join-Path $path "EBOOT.PBP"
$dst = "E:\PSP\GAME\CAT_Araclar\PSPOTIFY\EBOOT.PBP"
if (!(Test-Path -LiteralPath $src) -or !(Test-Path -LiteralPath $dst)) {
    throw "EBOOT backup or PSP USB target missing."
}
Copy-Item -LiteralPath $src -Destination $dst -Force
if ((Get-FileHash -LiteralPath $src -Algorithm SHA256).Hash -ne
    (Get-FileHash -LiteralPath $dst -Algorithm SHA256).Hash) {
    throw "BG-20 EBOOT restore failed checksum verification."
}
Write-Host "Previous PSPotify EBOOT restored; spotify.cfg unchanged." -ForegroundColor Green
