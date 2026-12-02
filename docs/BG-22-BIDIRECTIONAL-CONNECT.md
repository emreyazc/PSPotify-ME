# BG-22 — Bidirectional Spotify Connect (experimental EBOOT)

**Branch:** `feature/bg22-bidirectional-connect`, based on the BG-21
`feature/spotify-connect-remote` branch.

## Expected behavior

Spotify Connect normally has **one active playback target** per account.
Users may control the target from another Spotify device, and request a
transfer of the same playback session. This is not simultaneous playback
from every device.

- **PSP controls PC / phone / TV / speaker:** `Devices / Cihazlar` finds
  available devices from `GET /v1/me/player/devices` using the same
  account's existing PSPotify OAuth token. Select a device for Play,
  Pause, Next, Previous, supported Volume ±10 or **Transfer playback here**.
  Transfers call `PUT /v1/me/player` with one `device_ids` item, leaving
  the optional `play` property unset to preserve the user's pause/play state.
- **PC / phone controls PSP:** `Devices / Cihazlar` has a **PSP receiver**
  switch. The user explicitly enables it, registering the existing
  Dealer/connect-state receiver from `spotify/connect.c`. On successful
  registration, compatible Spotify apps may show the PSP and send
  play/transfer/pause/resume/next/previous/seek/volume/shuffle/repeat
  controls. Audio decoding is local to the PSP **EBOOT**. Registration alone
  does not prove device visibility on phones or TVs.
- **Both sides within one EBOOT:** Controller is accessible whether or not
  receiver is on. Receiver is **OFF by default**, and its on/off preference
  persists in `settings.ini`. The user can switch it off again.

## Safety scope

This feature edits only EBOOT source, UI translations, and documentation.
It intentionally does **not** alter, build or deploy the GAME or USER PRXs.
The existing hardware-verified BG-20 GAME playback remains unchanged, and
GAME Spotify activation stays manual after a game has loaded. The separate
0x2C USER priority fix tested on hardware may still be uncommitted locally:
**preserve it before switching Git branches**.

Connect receiver support comes from the older experimental proprietary
Dealer/connect-state implementation, **not** from a licensed Spotify eSDK.
The official Spotify Web API only controls devices that Spotify recognizes.
A PSP on a GAME PRX is not automatically a Spotify Connect target.
EBOOT -> XMB -> GAME continuous handoff is not provided in BG-22.

The official Spotify Web API requires appropriate read/modify playback
scopes and Premium for player controls. An existing PSPotify keymaster token
may receive 401 / 403 for official player endpoints despite successful
spclient music playback. 429 means the API has rate limited requests.
The Spotify REST API also omits some unsupported device models. The
private receiver protocol can change on Spotify's side.

A 204 response is **request acceptance**, not confirmation of audible output.
No source changes are made to `spotify.cfg` or tokens. Never share the
config or access tokens in issue reports.

## Build and hardware validation

1. Commit or stash local changes on `feature/bg19-native-spotify`, including
   the verified `0x2C` priority fix. Do not discard them with a force switch.
2. Fetch and switch to `feature/bg22-bidirectional-connect`.
3. Run `tools/build_bg20_eboot.ps1`, inspect the compile output, and ensure
   the EBOOT has been generated. **Compiler test is not performed here.**
4. Exit PSPotify and all GAMEs. Enable USB, then run
   `tools/install_bg20_eboot.ps1`; this makes an EBOOT backup and does
   not touch GAME/USER PRX or paired `spotify.cfg`.
5. On a PC logged into the same Spotify account, play a track. On the PSP,
   open `Devices`, refresh, select the PC. Test Pause, Play, Next/Previous,
   and Transfer Playback. Verify the audible PC sound and active-device badge.
   Repeat with a Spotify Connect-enabled TV or phone if available.
6. On the PSP, use the `PSP receiver` switch. From PC/phone Spotify,
   look for PSP in the device picker. If visible, select it and test
   transfer/remote pause/resume/skip/seek. Transfer back to the PC.
   If PSP never appears, do not call the implementation successful.
7. On instability, stop the test. Restore the prior EBOOT with
   `tools/restore_bg20_eboot.ps1`. Do not retry crashes with GAME
   auto-start, and do not deploy any new PRX for this test.

**Hardware status (3 December 2026):** The original BG-22 EBOOT was built
successfully on Windows/PSPDEV and booted on the PSP-3000. The desktop Spotify
Connect picker **did list PSP-3000**. Selecting it caused brief audible PSP
playback, but the desktop remained at "Connecting", the desktop's current
track did not transfer (PSP played the **first playlist track**), and PSP
audio later stopped. Thus, device discovery and initial audio activation
are confirmed; seamless Connect handoff is **not** confirmed.

**Follow-up source fix (awaiting rebuild/hardware test):**
- `spotify/connect.c` now resolves the exact incoming `Playback.current_track`
  by URI or, when URI is empty, by 16-byte GID (22-digit Spotify base62).
- Missing tracks in the first context page are inserted as the exact track
  before playback; if the transfer has no resolvable track, no first-song
  fallback occurs. Explicit PLAY commands retain the normal first-song
  fallback when no track is specified.
- Preserve a sane sender playback position; reject invalid timestamp jumps.
- `debug = on` in PSPotify's `settings.ini` records `CONNECT: state OK`
  and cluster ownership transitions without bearer tokens. The log is
  needed to diagnose the remaining desktop "Connecting" state and subsequent
  audio stop; do not assume this patch fixes those issues.

No GAME/USER PRX changes are included in the follow-up patch. After a
successful EBOOT-only build, use the existing backup installer. Do not
repeatedly trigger playback transfers during a crash, or share credentials.

Official references:
- https://developer.spotify.com/documentation/web-api/reference/get-a-users-available-devices
- https://developer.spotify.com/documentation/web-api/reference/transfer-a-users-playback
