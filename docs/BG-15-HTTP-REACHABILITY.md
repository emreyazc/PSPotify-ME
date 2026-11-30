# BG-15 — Optional plain-HTTP reachability preflight

Status: code committed; PSP SDK build and hardware test pending.

## Existing hardware baseline
- BG-14I user triggered network loading with SELECT + START + SQUARE **after** Metal Slug Anthology was already playable.
- Saved profile 1 timed out, profile 3 acquired GOT_IP.
- After 45 seconds the user-mode worker logged autonomous network-resource cleanup.
- Music remained playing; only small startup stutters were observed.
- Network PRX is NOT force-unloaded from GAME during play. Its image remains resident until GAME teardown.

## BG-15 addition
- No change to kernel GAME PRX or manual loader/menu/music controls.
- New opt-in file `ms0:/seplugins/pspotify_bg/http-probe.txt`; ASCII first character `1` enables **one** probe per worker lifetime. Missing file or `0` means Wi-Fi-only BG-14I behavior.
- After successful GOT_IP, user worker resolves `example.com`, opens a TCP socket to port 80, sends a minimal `GET / HTTP/1.0` request and reads at most 127 bytes.
- Logs stages with `BGHTTP:` prefix: resolver, TCP connection, HTTP status and reachability. Logs never contain the received response body, cookies, credentials or identifiers. No Spotify authentication and no TLS.
- The HTTP response may be 200, 301, 403, etc. Any well-formed HTTP status proves a server responded; status 200 is **not** required. A DNS resolution alone or TCP connection alone does NOT prove an HTTP response.
- DNS has an SDK timeout/retry parameter; send and receive timeouts use socket options. The worker's autonomous 45s network lifetime remains, but **synchronous DNS/connect calls may exceed that deadline on actual hardware**, depending on firmware implementation. Treat this as experimental; stop if frozen.
- PSP Wi-Fi must reach the internet. A phone hotspot may provide usable legacy PSP security even when a work Wi-Fi cannot.

## Build and install
Only the **network companion** was modified in BG-15. Keep the already-tested BG-14I `background/pspotify_bg.prx` installed on PSP.
```powershell
cd D:\Projects\PSPotify-ME
git pull --ff-only origin feature/background-audio-prx
docker run --rm `
  -v "D:\Projects\PSPotify-ME:/workspace" `
  -w /workspace/background/net_worker `
  pspdev/pspdev:latest sh -c 'make -j4'
if ($LASTEXITCODE -ne 0) { throw "BG-15 NET build failed" }
$folder = "E:\SEPLUGINS\pspotify_bg"
$src = "D:\Projects\PSPotify-ME\background\net_worker\pspotify_bg_net.prx"
$dst = "$folder\pspotify_bg_net.prx"
$backup = "$dst.bak_$(Get-Date -Format yyyyMMdd_HHmmss)"
Copy-Item $dst $backup -ErrorAction Stop
Copy-Item $src $dst -Force -ErrorAction Stop
if ((Get-FileHash $src).Hash -ne (Get-FileHash $dst).Hash) {
    throw "BG-15 hash mismatch"
}
Set-Content "$folder\user-loader.txt" "0" -NoNewline -Encoding ASCII
Set-Content "$folder\net-probe.txt" "0" -NoNewline -Encoding ASCII
Set-Content "$folder\net-loader.txt" "1" -NoNewline -Encoding ASCII
Set-Content "$folder\net-worker-enable.txt" "1" -NoNewline -Encoding ASCII
Set-Content "$folder\http-probe.txt" "1" -NoNewline -Encoding ASCII
```

## ONE hardware test
1. Start GAME normally with WLAN switch on; confirm music and game play. No network starts automatically.
2. With overlay closed, press SELECT + START + SQUARE **once**. Game may stutter briefly.
3. Allow up to 65 seconds of stable game play. Do not freeze/suspend game threads during test.
4. Exit GAME normally; collect `BGLOAD:` and `BGHTTP:` / `BGNET:` latest logs and `audio output failed` lines.
5. Immediately restore `net-loader.txt=0`, `net-worker-enable.txt=0`, `http-probe.txt=0`.
6. If frozen, hard-stop the experiment, disable those flags, and restore the backed-up **network PRX**. Do not replace working BG-14I GAME PRX.

## Acceptance
A network session after the manual chord contains:
- `BGNET: profile connected and GOT_IP`
- `BGHTTP: DNS resolved`
- `BGHTTP: TCP connected port 80`
- `BGHTTP: HTTP response status 0x000000C8` (example 200; may differ)
- `BGHTTP: HTTP response received; reachability verified`
- `BGNET: companion stopped and owned resources released`
- GAME + music remain stable.

This verifies basic unencrypted HTTP transport only, not HTTPS, Spotify auth or audio streaming.
