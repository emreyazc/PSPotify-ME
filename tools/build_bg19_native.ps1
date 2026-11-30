# BG-19 native Spotify USER PRX builder.
# Fetch pinned third-party sources with the Python that is already
# installed on Windows. The PSPDEV Docker image need not contain Python.
# Build only: DO NOT touch the verified BG-18 PRXs installed on PSP.
$ErrorActionPreference = "Stop"
Set-Location "D:\Projects\PSPotify-ME"

git fetch origin feature/bg19-native-spotify
if ($LASTEXITCODE -ne 0) { throw "BG-19 branch fetch failed" }
git switch feature/bg19-native-spotify
if ($LASTEXITCODE -ne 0) { throw "BG-19 checkout failed (uncommitted work?)" }
git pull --ff-only origin feature/bg19-native-spotify
if ($LASTEXITCODE -ne 0) { throw "BG-19 pull failed" }

# Confirmed earlier: py works on the Windows host. Fetch_sources only
# downloads and pins BearSSL + stb. No Spotify credentials are involved.
py -c "from scripts.build import fetch_sources; fetch_sources()"
if ($LASTEXITCODE -ne 0) { throw "Pinned Spotify libraries could not be prepared on Windows" }

# Use separate Docker commands. This avoids quoting/splitting a long
# sh -ec argument in Windows PowerShell 5.1.
$volume = "D:\Projects\PSPotify-ME:/workspace"
docker run --rm -v $volume -w /workspace pspdev/pspdev:latest cmake -S background/native_worker/deps -B background/native_worker/deps/build
if ($LASTEXITCODE -ne 0) { throw "BG-19 dependency CMake configure failed" }

docker run --rm -v $volume -w /workspace pspdev/pspdev:latest cmake --build background/native_worker/deps/build --parallel 4
if ($LASTEXITCODE -ne 0) { throw "BG-19 BearSSL/Vorbis compile failed" }

docker run --rm -v $volume -w /workspace pspdev/pspdev:latest make -C background/native_worker clean
if ($LASTEXITCODE -ne 0) { throw "BG-19 USER PRX clean failed" }

# Record the exact PSP compiler/linker diagnostic, not just the wrapper
# exception. Single-threaded make keeps the original first error readable.
$log = Join-Path (Get-Location).Path "bg19_compile.log"
$buildOutput = @(docker run --rm -v $volume -w /workspace pspdev/pspdev:latest make -C background/native_worker -j1 2>&1)
$buildExit = $LASTEXITCODE
$buildLines = @($buildOutput | ForEach-Object { $_.ToString() })
$buildLines | Set-Content -Path $log -Encoding UTF8
$buildLines | Select-Object -Last 35 | ForEach-Object { Write-Host $_ }
if ($buildExit -ne 0) {
    Write-Host "BG-19 compiler/linker output saved: $log" -ForegroundColor Yellow
    throw "BG-19 USER PRX compile/link failed (exit=$buildExit); see $log. DO NOT INSTALL."
}
if ($buildLines -match 'stubs out of order|could not fixup imports') {
    throw "BG-19 produced unsafe PSP import-order warnings. See $log. DO NOT INSTALL."
}

# The PSP linker can return exit 0 even with broken firmware imports.
# Validate NID/stub continuity in the linked ELF using Windows Python.
$elf = "D:\Projects\PSPotify-ME\background\native_worker\pspotify_bg_net.elf"
py scripts\verify_bg19_imports.py $elf
if ($LASTEXITCODE -ne 0) {
    throw "BG-19 firmware import table verification failed. DO NOT INSTALL."
}

# These ELF section sizes help diagnose 0x800200D9 (not enough free
# contiguous USER memory). psp-size is static evidence, not a hardware test.
Write-Host "BG-19 native USER PRX memory sections (text/data/BSS):" -ForegroundColor Cyan
docker run --rm -v $volume -w /workspace pspdev/pspdev:latest psp-size background/native_worker/pspotify_bg_net.elf
if ($LASTEXITCODE -ne 0) { throw "BG-19 ELF memory size inspection failed" }

$bin = "D:\Projects\PSPotify-ME\background\native_worker\pspotify_bg_net.prx"
if (!(Test-Path $bin)) { throw "BG-19 USER PRX output not found" }
Write-Host "BG-19 Native USER PRX built: $bin" -ForegroundColor Green
Write-Host "Do not install before we have checked build output and PSP memory requirements." -ForegroundColor Yellow
