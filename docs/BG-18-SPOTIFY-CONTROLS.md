# BG-18 — Control Spotify Desktop from PSP while GAME runs

**Status (30 Nov 2026): PSP-3000 HARDWARE TEST PASSED.** BG-17
live Spotify audio playback *and* smooth Metal Slug gameplay were
confirmed by the user on PSP-3000 / ARK-5 (30 November 2026).
BG-18 extends that working path only in opt-in live-stream mode.

## User experience (existing overlay unchanged)

- Open PSPotify in-game overlay: **L + R + TRIANGLE**.
- Navigate using UP/DOWN, choose a row with **X**.
- While **SPOTIFY LIVE - PC CONTROL** is shown:
  - **NEXT TRACK** -> send Spotify Desktop next-media-key.
  - **PREV TRACK** -> send previous-media-key.
  - **PAUSE / PLAY** -> send play/pause-media-key.
- **MUSIC VOL** remains the PSP output level, **GAME VOL** remains game level.
- Close with CIRCLE or L+R+TRIANGLE, continue playing.
- Without an active Spotify live audio session, all those
  rows revert to the original BG-14I local WAV controls.

No Spotify credentials are used in this mode. The PC must remain on
running Spotify Desktop and the BG-18 audio sender. Windows media keys
usually act on the currently active Windows media session, which may not
be Spotify if another media app is playing.

## Architecture

\`\`\`
PSP menu buttons (BG kernel PRX)
  -> BG-18 shared ring v2 control mailbox (no WLAN on GAME thread)
  -> BG user PRX checks for pending request after UDP audio reads
  -> three duplicate keyed PSC1 UDP command datagrams
  -> authenticated Spotify Desktop audio sender socket on Windows
  -> Win32 SendInput media-key down/up -> Spotify Desktop playback
\`\`\`

The existing PCM audio UDP transport stays unchanged (\`PSA1\` frame
format and port **19116**). The PC already sends UDP audio to the PSP
from an OS-chosen local port. USER PRX learns that *exact* return
address from authenticated audio packets and sends control packets
back. The Windows sender polls its **same** socket between captured
audio blocks and validates source PSP IPv4, pairing key, sequence,
length, reserved bits, and supported command ID.

\`PSC1\` control packet:
- 4 bytes ASCII \`PSC1\`
- 8 bytes matching stream-key.txt (exact same key as BG-17 audio)
- uint32 big-endian command sequence
- uint16 big-endian command ID (1=play/pause, 2=next, 3=previous)
- uint16 zero flags

The USER side sends three copies to reduce 802.11b UDP control loss;
the PC side accepts each sequence only once. Single pending command in
the ring stops rapid input from overwriting a previous unsent command.
No control operation blocks the GAME audio loop.

**Long pause reliability:** BG-18 runs the Windows UDP control listener
in a dedicated thread so blocked WASAPI capture cannot prevent RESUME.
The thread also transmits an authenticated 12-byte `PSH1` heartbeat
every second from the very same UDP source port. After at least one
authenticated audio packet, the USER PRX accepts heartbeat packets
**only from the already authenticated audio peer** and extends the
five-second inactivity deadline. No fake PCM is added to the ring;
the GAME outputs normal silence-padding during pause. When the Windows
sender exits, heartbeat ceases and the USER PRX falls back to WAV after
the inactivity timeout.

**Compatibility note:** BG-18 bumps \`BG_STREAM_RING_VERSION\` from 1 to
**2** and changes the ring allocation size. **Both** GAME PRX
(\`background/pspotify_bg.prx\`) and USER PRX
(\`background/net_worker/pspotify_bg_net.prx\`) must be built and
deployed **together**. Do not mix BG-17 and BG-18 PRXs.

## First: build and validate without touching the PSP

Windows PowerShell:

\`\`\`powershell
cd D:\Projects\PSPotify-ME
git pull --ff-only origin feature/background-audio-prx
if ($LASTEXITCODE -ne 0) { throw "git pull failed" }

docker run --rm \`
    -v "D:\Projects\PSPotify-ME:/workspace" \`
    -w /workspace/background \`
    pspdev/pspdev:latest sh -c 'make clean && make -j4'
if ($LASTEXITCODE -ne 0) { throw "GAME PRX build failed; STOP" }

docker run --rm \`
    -v "D:\Projects\PSPotify-ME:/workspace" \`
    -w /workspace/background/net_worker \`
    pspdev/pspdev:latest sh -c 'make clean && make -j4'
if ($LASTEXITCODE -ne 0) { throw "USER PRX build failed; STOP" }

py tools\spotify_live_bridge.py --self-test
if ($LASTEXITCODE -ne 0) { throw "Packet framing test failed" }
py -m unittest discover -s tools -p 'test_spotify_*.py'
if ($LASTEXITCODE -ne 0) { throw "BG-18 control protocol tests failed" }
\`\`\`

The portable C ring tests can also be run with a host C compiler:

\`\`\`sh
cd background
cc -std=c99 -Wall -Wextra -Werror bg_stream_ring.c tests/test_bg_stream_ring.c -o /tmp/test_bg_ring
/tmp/test_bg_ring
\`\`\`

**Stop before deployment if any build or test fails.**

## Deployment (after clean build)

1. Stop the BG-17 Windows sender (Ctrl+C), exit the PSP GAME, and
   safely reconnect PSP over USB. Keep the GAME closed when replacing PRXs.
2. Copy both current PSP PRXs to uniquely timestamped backups (including
   both pre-BG-18 PRXs) before overwriting anything.
3. Upload **both** newly compiled PRXs, verify SHA-256 hashes.
   Restore **both** backups if copying/verifying fails.
4. Keep existing BG-17 flags: \`net-loader.txt=1\`,
   \`net-worker-enable.txt=1\`, \`stream-mode.txt=1\`,
   \`stream-live.txt=1\`, \`stream-demo.txt=0\`,
   \`http-probe.txt=0\`, \`pause-game.txt=0\`.
5. Reuse the existing \`stream-key.txt\` (do **not** regenerate key).
   Run new sender with the **same** existing CLI:
   \`\`\`powershell
   py tools\spotify_live_bridge.py --psp-ip 192.168.1.6 --key $global:PSPotifyLiveKey --device "A27"
   \`\`\`
   If the key variable is empty in a new shell, reload it from PSP while
   USB is connected, but do not print or paste it.
6. Play a Spotify song on PC. On PSP enter Metal Slug gameplay; with
   PSPotify menu **closed**, launch USER network module once using
   SELECT+START+SQUARE. Wait for live Spotify music.
7. Open overlay L+R+TRIANGLE, select **NEXT TRACK** and press X once.
   Then try PAUSE/PLAY, and PREV TRACK only after the initial controls
   work; don't spam. Confirm the actual Spotify Desktop song changes
   without audio/game lag.
8. Use Ctrl+C to stop PC sender, exit game normally, reconnect USB and
   collect last 25 lines of control / stream logs.

Useful logs:
\`\`\`powershell
$folder = "E:\SEPLUGINS\pspotify_bg"
Get-Content "$folder\status.log" | Select-String 'BGCTRL:|BGSTREAM:|audio output failed' | Select-Object -Last 25
Get-Content "$folder\net-worker.log" | Select-String 'BGCTRL:|BGSPOTIFY:' | Select-Object -Last 25
\`\`\`
Windows sender should show \`BG-18 media control from PSP: NEXT\`,
\`PLAY_PAUSE\`, etc.

## Scope and risks

- This is **remote media-key control of Spotify Desktop**, not control
  of the official Spotify app on PSP or direct PSP Spotify OAuth.
- Source remains LIVE PCM via Windows; full standalone PSP playback is
  a later project.
- Media-key dispatch is OS-level and could target other active media
  players on PC. Stop their playback during initial test.
- PC may filter reverse UDP on some firewalls; if audio works but the
  keys do nothing, inspect Windows console and BGCTRL logs, do not
  reinstall the game or change random PSP Wi-Fi profiles.
- No long-session reliability or device-wide compatibility claims
  until tested on hardware.

## BG-18 hardware acceptance — 30 Nov 2026

The user installed both BG-18 GAME and USER PRXs, ran the Windows
Spotify Desktop bridge, and verified **all three remote control actions**
on PSP-3000 / ARK-5 during the in-game Spotify session:

- NEXT TRACK: changed Spotify Desktop to the next song.
- PREV TRACK: changed Spotify Desktop to the previous song.
- PAUSE / PLAY: both pause and resume worked.
- User reported that **all three reacted immediately** and worked smoothly.
- Earlier BG-17 game-playback coexistence was also confirmed: Metal Slug
  remained playable without noticeable stutter or audio interruption.

The preceding BG-18 SDK compile completed for **both** PRXs, Python
packet-framing self-test passed and **13 Python protocol tests passed**.
This confirms the in-game GAME -> USER -> Windows media-key control
path on physical PSP hardware. Long-session resilience, other games
and standalone PSP Spotify decoding are separate future milestones.

**Result:** BG-18 remote controls accepted for the observed hardware
session. Do not request repetitive basic next/previous/pause tests.
