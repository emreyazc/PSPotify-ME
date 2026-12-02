# BG-20: build the PSPotify ME EBOOT with the XMB playlist selector.
# Does not install anything to PSP; the previous EBOOT remains untouched.
$ErrorActionPreference = "Stop"
$root = "D:\Projects\PSPotify-ME"
Set-Location $root

py scripts\prepare_bg20_eboot.py
if ($LASTEXITCODE -ne 0) {
    throw "BG-20 source/font preparation failed; EBOOT not installed."
}

$log = Join-Path $root "bg20_eboot_compile.log"
$volume = "$root" + ":/workspace"

# Windows Git can check out .sh files with CRLF. Docker's /bin/sh reads
# the mounted file as-is, so the CR after "set -eu" becomes an illegal
# option. Create a temporary BOM-free LF copy, run it, and always remove it.
# Do not modify the tracked .sh file or the user's Git working tree.
$shellSource = Join-Path $root "tools\build_bg20_eboot.sh"
$shellTempName = "bg20_eboot_docker_lf_$PID.sh"
$shellTemp = Join-Path $root $shellTempName
$original = [System.IO.File]::ReadAllText($shellSource)
$normalized = $original.Replace("`r`n", "`n").Replace("`r", "`n")
[System.IO.File]::WriteAllText(
    $shellTemp, $normalized, (New-Object System.Text.UTF8Encoding($false))
)
# In Windows PowerShell 5.1, native stderr becomes NativeCommandError.
# With ErrorActionPreference=Stop it throws at the FIRST CMake error and
# prevents the complete log from being written. Temporarily allow normal
# native command errors, capture both streams, then restore strict mode.
$previousPreference = $ErrorActionPreference
try {
    $ErrorActionPreference = "Continue"
    $output = @(docker run --rm -v $volume -w /workspace pspdev/pspdev:latest sh "/workspace/$shellTempName" 2>&1)
    $exitCode = $LASTEXITCODE
}
finally {
    $ErrorActionPreference = $previousPreference
    if (Test-Path -LiteralPath $shellTemp) {
        Remove-Item -LiteralPath $shellTemp -Force
    }
}
$lines = @($output | ForEach-Object { $_.ToString() })
$lines | Set-Content -Path $log -Encoding UTF8
if ($exitCode -ne 0) {
    $lines | Select-Object -Last 100 | ForEach-Object { Write-Host $_ }
    Write-Host "Full PSP/CMake output: $log" -ForegroundColor Yellow
    throw "BG-20 EBOOT compilation failed (exit=$exitCode); DO NOT INSTALL."
}
$lines | Select-Object -Last 50 | ForEach-Object { Write-Host $_ }
if ($lines -match 'stubs out of order|could not fixup imports') {
    throw "BG-20 unsafe PSP import diagnostics. DO NOT INSTALL."
}
$bin = Join-Path $root "build-bg20\EBOOT.PBP"
if (!(Test-Path -LiteralPath $bin)) {
    throw "BG-20 EBOOT.PBP missing. DO NOT INSTALL."
}
Write-Host "BG-20 experimental EBOOT built: $bin" -ForegroundColor Green
Write-Host "Installation is a separate opt-in step with an EBOOT backup."
