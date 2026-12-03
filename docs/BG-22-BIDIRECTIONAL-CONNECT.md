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

## BG-22 repeat-transfer / ownership bug (3 December 2026)

Hardware log (debug enabled, 18,931 bytes, last modified 07:09 local)
confirmed the incoming transfer sequence:

| Time (seconds after start) | Evidence |
|---:|---|
| 24.783 | NEW_DEVICE HTTP 200; PSP online |
| 35.864 | Transfer requested, GID resolved, position 118 ms |
| 38.197 | PSP starts correct song |
| 41.162 | PSP reports is_active=1, playing=1; HTTP 200 |
| 49.271 | Another transfer for **same song** and **118 ms** |
| 53.675 | PSP unnecessarily restarts same song |
| 63.541 | Cluster says **another device took over** |
| 64.869 | PSP incorrectly reports **active=1, playing=0** |
| 84.089 | Another transfer to PSP at ~87 s |
| 97.346 | Yet another transfer to same track at ~83 s |
| 106.217 | Another device takes over again |

**Confirmed from PSP code:** the second and fourth transfers rebuild the queue
with a new negative `connect_key` and restart the existing stream. The
`CONNECT_RELEASE` handler pauses but leaves the loaded queue and `is_active`
set, incorrectly reporting that PSP still owns playback. The PLAYER logs show
0 network buffering waits; this failure is not evidence of CDN starvation.

**Follow-up source patch (NOT yet cross-compiled or hardware tested):**
- Mark `CONNECT_PLAY` operations with `is_transfer` in `connect_command`.
- Ignore same-track, same-context retransfers when already playing (both in
  dealer thread before loading context and in UI before rebuilding the queue).
  Emit state acknowledgement without restarting the decoder.
- Stop local playback and immediately report `is_active=false` when the
  server selects a different device; send `BECAME_INACTIVE` (reason 7).
- Inspect the active device ID in the Connect-state HTTP 200 **response**
  and log only `PSP` versus `another/none`, without leaking IDs or tokens.
  An HTTP 200 response alone does not confirm cluster ownership.

This should eliminate avoidable repeats and inconsistent relinquishment, but
Spotify desktop remaining stuck on "Connecting" may involve additional
session/cluster protocol differences. Do not claim full Connect compliance
until the next real-device test. Keep `debug = on` until diagnosed, then
turn it off to avoid sustained memory-stick writes.

## Current audit / next work (03 December 2026, 07:22 hardware log)

The newer EBOOT was **built, installed, and hardware tested**. It correctly
resolved the transferred track from GID and ignored repeated transfers without
restarting audio. However, the **desktop continued to play simultaneously with
PSP and remained "Connecting"**, then Spotify reported another active device;
the PSP stopped and relinquished control. Thus **full Connect handoff is NOT
verified**. In the log `queue[499]` was seen; the fixed-size queue can lose
next-track ordering, but the observed stop was due to `CONNECT_RELEASE`, not a
proven natural end-of-track.

Deep root-cause audit, prioritized implementation / test plan, and the separately
requested **black-screen / white technical startup text replacement** backlog:
[BG-22 Connect deep audit (03 December 2026)](BG-22-CONNECT-DEEP-AUDIT-2026-12-03.md).

This section supersedes the earlier "NOT yet cross-compiled or hardware tested"
status statements above for the duplicate-transfer / ownership patch only.
**Do not modify GAME / USER background PRX while solving this EBOOT issue.**

## BG-23 — Session IDs and ownership diagnostics (awaiting device test)

After the 03 December 2026 audit, the EBOOT-only Connect receiver was updated
on this branch to emit a stable `PlayerState.session_id`, a monotonic
`PutStateRequest.message_id`, and privacy-safe diagnostics for server
`active_device_id`, session agreement, `need_full_player_state`, and Dealer
WebSocket disconnect causes. The first BG-23 patch has **not** been PSPDEV
cross-compiled or tested on hardware yet; it must not be described as a proven
fix for the desktop remaining on "Connecting" or both PC/PSP playing.

See [BG-23 handoff validation notes](BG-23-CONNECT-SESSION-HANDOFF.md).
The **black debug screen / white technical startup text replacement** remains
recorded in [the deep audit](BG-22-CONNECT-DEEP-AUDIT-2026-12-03.md#5-aÇiliŞ-ekrani--ui-backlog--unutulmayacak).
