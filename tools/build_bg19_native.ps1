# BG-19 native Spotify USER PRX builder.
# Does not install any files to the PSP, and leaves the successful BG-18
# GAME/USER PRXs on the console completely untouched.
$ErrorActionPreference = "Stop"
Set-Location "D:\Projects\PSPotify-ME"

git fetch origin feature/bg19-native-spotify
if ($LASTEXITCODE -ne 0) { throw "BG-19 branch fetch failed" }
git switch feature/bg19-native-spotify
if ($LASTEXITCODE -ne 0) { throw "BG-19 checkout failed (uncommitted work?)" }
git pull --ff-only origin feature/bg19-native-spotify
if ($LASTEXITCODE -ne 0) { throw "BG-19 pull failed" }

$command = 'python3 -c "from scripts.build import fetch_sources; fetch_sources()" && cmake -S background/native_worker/deps -B background/native_worker/deps/build -G "Unix Makefiles" && cmake --build background/native_worker/deps/build --parallel 4 && make -C background/native_worker clean && make -C background/native_worker -j4'
docker run --rm -v "D:\Projects\PSPotify-ME:/workspace" -w /workspace pspdev/pspdev:latest sh -ec $command

if ($LASTEXITCODE -ne 0) {
    throw "BG-19 USER PRX compilation failed. DO NOT INSTALL."
}
$bin = "D:\Projects\PSPotify-ME\background\native_worker\pspotify_bg_net.prx"
if (!(Test-Path $bin)) { throw "BG-19 PRX output not found" }
Write-Host "BG-19 Native USER PRX built: $bin" -ForegroundColor Green
Write-Host "Do not install before we have checked the output and memory requirements." -ForegroundColor Yellow
