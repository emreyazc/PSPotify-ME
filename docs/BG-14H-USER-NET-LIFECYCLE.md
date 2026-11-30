# BG-14H — Controlled rollback of BG-14G, user-owned network cleanup

Status: source committed, **not yet built or hardware-tested**.

## Evidence and scope
- BG-14F established saved Wi-Fi profile fallback (1 failed, 3 got IP) on PSP-3000/ARK-5.
- BG-14G added a separate kernel supervisor that calls network user-PRX `sceKernelStopModule` / `sceKernelUnloadModule` while GAME executes. User reported PSP froze during the BG-14G test, hard-powered off, then restored time-stamped BG-14F PSP backup `pspotify_bg.prx.bak_20261130_213309` and confirmed GAME, audio menu, pause, next/previous all work.
- **Crash causality has not been proven** without crash-session logs; the supervisor and concurrent module stopping are plausible risks.
- User's restored PSP build is the known good reference. Network flags OFF.

## Fix strategy
1. Remove kernel supervisor thread, semaphore and asynchronous unload from GAME plugin (restore BG-14F loading style). Keep BG-14G's exact audio output error code diagnostic.
2. Never stop/unload **network PRX** during active GAME from the kernel GAME worker; only the already-validated canary uses the existing 8s timed module stop.
3. Bound the **user-mode network worker itself**: it owns a 45-second wall-clock preflight from thread start, including profile attempts and successful connected hold. Its own worker thread calls `cleanup_network()` then writes `BGNET: companion stopped and owned resources released`. This validates APCTL disconnect/term without concurrent kernel module unload.
4. The user PRX image remains resident until platform/game teardown; its module unload is **not verified and explicitly out of scope** for BG-14H. No Spotify traffic, credentials or streaming.

## Build
```powershell
cd D:\Projects\PSPotify-ME
git pull --ff-only origin feature/background-audio-prx
docker run --rm `
  -v "D:\Projects\PSPotify-ME:/workspace" `
  -w /workspace/background `
  pspdev/pspdev:latest sh -c 'make -j4'
if ($LASTEXITCODE -ne 0) { throw "GAME build failed" }
docker run --rm `
  -v "D:\Projects\PSPotify-ME:/workspace" `
  -w /workspace/background/net_worker `
  pspdev/pspdev:latest sh -c 'make -j4'
if ($LASTEXITCODE -ne 0) { throw "network build failed" }
```

## Staged PSP validation
- Preserve working on-device PRX and backups. Use network flags **0** on first boot after replacing both PRX files; confirm GAME, menu, music and next/previous still work.
- For a single controlled network session only, enable both `net-loader.txt=1`, `net-worker-enable.txt=1` and ensure `user-loader.txt=0`, `net-probe.txt=0`. Use PSP-compatible saved Wi-Fi profile, WLAN switch ON.
- Run Metal Slug Anthology for 60s after music starts, then exit. Read **new log lines from that session only**. Expect `BGNET: autonomous 45s network preflight enabled`, profile attempt/GOT_IP, `BGNET: 45s lifetime reached; autonomous cleanup`, `BGNET: companion stopped and owned resources released`. No `BGLOAD: network PRX unloaded` expected during GAME.
- Reset both network flags to `0` after log retrieval. If freeze happens, back out to the exact known-good on-device PRX backup and preserve logs.
- The known-good reference may not include BG-14G audio error diagnostics; preserve the backup unmodified.

## Acceptance
Network resource cleanup only: log shows a new session, startup and successful autonomous cleanup, plus game/music/menu stable. This does not prove PRX unload, internet reachability or Spotify playback. A missing resource cleanup marker is NOT PASS.
