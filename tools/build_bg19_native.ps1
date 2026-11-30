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

docker run --rm -v $volume -w /workspace pspdev/pspdev:latest make -C background/native_worker -j4
if ($LASTEXITCODE -ne 0) { throw "BG-19 USER PRX compile/link failed. DO NOT INSTALL." }

$bin = "D:\Projects\PSPotify-ME\background\native_worker\pspotify_bg_net.prx"
if (!(Test-Path $bin)) { throw "BG-19 USER PRX output not found" }
Write-Host "BG-19 Native USER PRX built: $bin" -ForegroundColor Green
Write-Host "Do not install before we have checked build output and PSP memory requirements." -ForegroundColor Yellow
