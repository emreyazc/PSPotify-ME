# BG-19: rebuild only the GAME loader with a reduced native USER-start stack.
# No PSP files are modified here. The existing USER PRX need not be rebuilt.
$ErrorActionPreference = "Stop"
$root = "D:\Projects\PSPotify-ME"
Set-Location $root

$volume = "$root" + ":/workspace"
$log = Join-Path $root "bg19_game_compile.log"
docker run --rm -v $volume -w /workspace pspdev/pspdev:latest make -C background clean
if ($LASTEXITCODE -ne 0) { throw "BG-19 GAME clean failed" }

$output = @(docker run --rm -v $volume -w /workspace pspdev/pspdev:latest make -C background -j1 2>&1)
$exitCode = $LASTEXITCODE
$lines = @($output | ForEach-Object { $_.ToString() })
$lines | Set-Content -Path $log -Encoding UTF8
$lines | Select-Object -Last 35 | ForEach-Object { Write-Host $_ }

if ($exitCode -ne 0) { throw "BG-19 GAME PRX build failed (exit=$exitCode). See $log" }
if ($lines -match "stubs out of order|could not fixup imports") {
    throw "BG-19 GAME build contains unsafe import ordering warning. See $log"
}

$prx = Join-Path $root "background\pspotify_bg.prx"
if (!(Test-Path $prx)) { throw "BG-19 GAME PRX output missing" }
$code = Join-Path $root "background\bg_user_loader.c"
if ((Get-Item $prx).LastWriteTimeUtc -lt (Get-Item $code).LastWriteTimeUtc) {
    throw "Built GAME PRX is older than its loader source. Refusing stale artifact."
}
Write-Host "BG-19 GAME loader built: $prx" -ForegroundColor Green
Write-Host "The new GAME PRX is experimental; install only with the safe backup script." -ForegroundColor Yellow
