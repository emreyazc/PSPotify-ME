# BG-21: PSP as remote controller for desktop Spotify (experimental)

**Branch:** `feature/spotify-connect-remote` (forked from the hardware-confirmed BG-20 SAFE branch). This does **not** modify, rebuild, or install any GAME/USER PRX files.

## Goal

While Spotify is playing on a Windows PC under the same Spotify account, launch PSPotify ME on the PSP, go to **Devices / Cihazlar**, and control the PC player from the PSP. Playback audio stays on the PC. The PSP is the **controller**, not the audio source, in this mode.

## Initial implementation

- Outbound device discovery: `GET https://api.spotify.com/v1/me/player/devices`
- Select a returned device (e.g. a Windows desktop), then use `Play`, `Pause`, `Next`, `Previous`, `Volume +10`, `Volume -10`.
- Only that selected device's `device_id` receives requests. Selecting the device does **not** silently transfer playback or interrupt local PSP playback.
- Uses the Spotify Bearer token already held in memory by PSPotify ME. Never persists tokens in the shared GAME playlist file; never logs tokens or passwords.
- A single bounded loader thread performs each HTTP call asynchronously; no new audio thread or PSP GAME networking.
- HTTP 204 indicates Spotify accepted a control request; actual audible results must be checked on the PC.
- Responses 401, 403 and 429 are surfaced as errors. The Spotify Web API (2026) requires appropriate access/scopes and typically Premium for player controls. Existing PSPotify's keymaster credentials may not be accepted by the official Web API; **no hardware test yet**.
- No desktop companion is required *if the Spotify Web API authorizes the existing token*. A local Windows bridge is an alternative if it does not.

## Build and install (EBOOT only)

On Windows, preserve the currently working BG-20 GAME/USER pair, and do **not** use `build_bg19_native.ps1` while on this branch (that script switches back to the previous feature branch).

```powershell
cd D:\Projects\PSPotify-ME
git fetch origin feature/spotify-connect-remote
git switch --track origin/feature/spotify-connect-remote
.\tools\build_bg20_eboot.ps1
```

The build must finish without any PSP compiler errors. Stop PSPotify and any PSP GAME, mount USB as E:, then:

```powershell
.\tools\install_bg20_eboot.ps1
```

The installer creates a timestamped backup of the prior EBOOT, verifies SHA-256, and leaves `spotify.cfg`, `settings.ini`, and GAME/USER PRX files alone.

## First hardware test

1. Start the official Spotify desktop app on the Windows PC and play a track in the same Spotify account.
2. Start PSPotify ME from XMB and enter the **Devices / Cihazlar** tab.
3. The screen queries the user's available Spotify Connect devices. If the PC appears, highlight and select it; try **Pause** and **Play** first, then Next/Previous.
4. If it fails, note the message (no devices / API access / rate limited); set `debug = on` in PSPotify's own `settings.ini`, relaunch, and review PSPotify's private `spotify.log`. Do not share contents of `spotify.cfg` or any access tokens.
5. To restore previous EBOOT after a failed test, stop PSPotify, mount USB as E:, run `.\tools\restore_bg20_eboot.ps1`.

## Status and limits

Source only, **not yet compiled or hardware verified**. Does not yet include a remote Now Playing visualizer, playback transfer among devices, device polling, or full Spotify Connect bidirectional integration. Avoid asserting smartphone feature parity until the official device listing and commands work on PSP hardware.

The known GAME pause-menu Spotify audio stutter and the opt-in `audio-diag.txt` tracing from BG-20 remain separate unresolved work.
