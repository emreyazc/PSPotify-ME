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
$output = @(docker run --rm -v $volume -w /workspace pspdev/pspdev:latest sh tools/build_bg20_eboot.sh 2>&1)
$exitCode = $LASTEXITCODE
$lines = @($output | ForEach-Object { $_.ToString() })
$lines | Set-Content -Path $log -Encoding UTF8
$lines | Select-Object -Last 50 | ForEach-Object { Write-Host $_ }
if ($exitCode -ne 0) {
    throw "BG-20 EBOOT compilation failed (exit=$exitCode); see $log. DO NOT INSTALL."
}
if ($lines -match 'stubs out of order|could not fixup imports') {
    throw "BG-20 unsafe PSP import diagnostics. DO NOT INSTALL."
}
$bin = Join-Path $root "build-bg20\EBOOT.PBP"
if (!(Test-Path -LiteralPath $bin)) {
    throw "BG-20 EBOOT.PBP missing. DO NOT INSTALL."
}
Write-Host "BG-20 experimental EBOOT built: $bin" -ForegroundColor Green
Write-Host "Installation is a separate opt-in step with an EBOOT backup."
