# BG-17 — Spotify Desktop -> Windows WASAPI -> PSP GAME audio

**Status (30 Nov 2026): BG-17 LIVE AUDIO HARDWARE SUCCESS.** The user
confirmed hearing real Spotify Desktop playback through the PSP while
running the GAME-mode workflow. The BG-17 USER PRX compiled successfully;
Windows dependencies installed, UDP packet self-test PASS and 6/6 unit
tests PASS. BG-16B GAME PRX remains unchanged. Sender/receiver diagnostics,
end-to-end latency, game fluidity and long-session stability have not yet
been separately documented; do not infer those details from the audible
playback result.

This is a way to hear **real Spotify Desktop playback** during a PSP game,
not a Spotify DRM bypass or a standalone PSP Spotify decoder. The PC must
remain on, with Spotify Desktop playing. Audio is captured from the chosen
Windows audio output and streamed live; it is never stored by this bridge.
**Important:** Windows WASAPI output loopback captures every application
that uses the selected output device, not only Spotify. Route Spotify to a
dedicated Windows audio output/virtual cable if other desktop audio should
be excluded.

## Signal path

\`\`\`
Spotify Desktop authenticated playback on Windows
  -> selected Windows speaker / virtual output (WASAPI loopback)
  -> tools/spotify_live_bridge.py (float -> PCM16 44100 stereo)
  -> private LAN UDP port 19116 (PSA1 header + 8-byte pairing key)
  -> PSP user PRX / saved Wi-Fi profile 3 / "YAZICI PSP"
  -> bg_stream_ring_push()
  -> BG-16B existing GAME PRX / existing audio channel + overlay controls
\`\`\`

Previously observed network configuration (may change under DHCP):
- PC Wi-Fi: **192.168.1.8**
- PSP: **192.168.1.6**; SSID: **YAZICI PSP**; router: 192.168.1.1
- Both must be reachable on the local network. Guest/AP client isolation
  can block peer-to-peer packets even if addresses share a subnet.

UDP audio packet: 4 ASCII bytes \`PSA1\`, 8 bytes secret, big-endian
uint32 sequence, big-endian uint16 frame count, uint16 flags (zero),
then <=256 frames of signed 16-bit little-endian stereo PCM at 44.1 kHz.
Total <=1044 bytes, avoiding ordinary Ethernet IP fragmentation.
The receiver checks secret, frame count, packet length and sequencing.
It pads a few lost packets with silence, writes to the SPSC ring,
buffers ~0.5s before the GAME PRX switches source, and sends EOS
when sender goes silent for 5 seconds (15 seconds before first packet).
It never calls the Spotify private API or the PSP Media Engine.

**Permission gates:** both \`net-loader.txt=1\` and
\`net-worker-enable.txt=1\` are required, and the user must manually press
SELECT+START+SQUARE while playing a GAME. Shared ring requires
\`stream-mode.txt=1\`. Live mode requires \`stream-live.txt=1\`,
\`stream-demo.txt=0\`, \`http-probe.txt=0\` and
\`stream-key.txt\` containing precisely 16 hex characters without newline.
If absent/invalid key, no UDP listening occurs.

## Build only the updated USER PRX (PC PowerShell)

\`\`\`powershell
cd D:\Projects\PSPotify-ME
git pull --ff-only origin feature/background-audio-prx
if ($LASTEXITCODE -ne 0) { throw "git pull failed" }

docker run --rm \`
  -v "D:\Projects\PSPotify-ME:/workspace" \`
  -w /workspace/background/net_worker \`
  pspdev/pspdev:latest sh -c 'make clean && make -j4'
if ($LASTEXITCODE -ne 0) { throw "BG-17 USER PRX build failed. STOP." }

py -m pip install -r tools/spotify_live_requirements.txt
py tools/spotify_live_bridge.py --self-test
py -m unittest discover -s tools -p test_spotify_live_bridge.py
\`\`\`

If both tests complete, safely back up and install
\`background/net_worker/pspotify_bg_net.prx\` to
\`E:\SEPLUGINS\pspotify_bg\pspotify_bg_net.prx\`. **Do not change**
\`pspotify_bg.prx\` (already hardware-verified BG-16B GAME).

Generate and persist a random key once; for PowerShell 5.1+:

\`\`\`powershell
$folder = "E:\SEPLUGINS\pspotify_bg"
$keyfile = "$folder\stream-key.txt"
if (!(Test-Path $keyfile)) {
    $bytes = New-Object byte[] 8
    $rng = [System.Security.Cryptography.RandomNumberGenerator]::Create()
    try { $rng.GetBytes($bytes) } finally { $rng.Dispose() }
    $key = ([BitConverter]::ToString($bytes)).Replace("-","").ToLowerInvariant()
    Set-Content $keyfile $key -NoNewline -Encoding ASCII
}
$key = (Get-Content $keyfile -Raw).Trim()
if ($key -notmatch '^[0-9a-f]{16}$') { throw "Bad stream key!" }
\`\`\`

Before disconnecting PSP USB:
\`\`\`powershell
Set-Content "$folder\user-loader.txt" "0" -NoNewline -Encoding ASCII
Set-Content "$folder\net-probe.txt" "0" -NoNewline -Encoding ASCII
Set-Content "$folder\http-probe.txt" "0" -NoNewline -Encoding ASCII
Set-Content "$folder\pause-game.txt" "0" -NoNewline -Encoding ASCII
Set-Content "$folder\stream-demo.txt" "0" -NoNewline -Encoding ASCII

Set-Content "$folder\net-loader.txt" "1" -NoNewline -Encoding ASCII
Set-Content "$folder\net-worker-enable.txt" "1" -NoNewline -Encoding ASCII
Set-Content "$folder\stream-mode.txt" "1" -NoNewline -Encoding ASCII
Set-Content "$folder\stream-live.txt" "1" -NoNewline -Encoding ASCII
\`\`\`

## Run one Spotify GAME test

1. Use Spotify Desktop to **play a song**, routed to the selected Windows
   output; keep Windows and PSP connected to the same router.
2. Unplug PSP USB safely. In the **same PowerShell session** as \`$key\`
   above, start sender: \`py tools/spotify_live_bridge.py --psp-ip 192.168.1.6 --key $key\`.
   Use \`--list-devices\` if Spotify's audio is not on the default output.
   This command keeps running until Ctrl+C; streaming starts immediately.
3. On PSP: WLAN switch ON, launch **Metal Slug Anthology**, enter gameplay,
   ensure existing WAV playback works, close PSPotify overlay, then press
   **SELECT+START+SQUARE only once**. The PSP first tries profile 1 and
   then (as earlier hardware tests showed) connects to profile 3.
4. Listen while playing normally. PSP should begin using the streamed
   PC Spotify output after a ~0.5s prebuffer; the initial Wi-Fi
   connection and 1.49s ring capacity add latency.
5. Stop the PC sender with Ctrl+C. After ~5 seconds without authentic
   packets, PSP should revert to its WAV source. Exit GAME normally.
   Do **not** retry immediately if any freeze/shutdown occurs.

Inspect newest logs:
\`\`\`powershell
$folder = "E:\SEPLUGINS\pspotify_bg"
Get-Content "$folder\net-worker.log" | Select-String "BGSPOTIFY:|BGNET:" | Select-Object -Last 30
Get-Content "$folder\status.log" | Select-String "BGSTREAM:|BGLOAD:|audio output failed" | Select-Object -Last 25
\`\`\`

Expected: \`BGSPOTIFY: Wi-Fi GOT_IP\`,
\`BGSPOTIFY: LIVE UDP ready on port 19116\`,
\`BGSPOTIFY: first authenticated Spotify audio packet\`,
\`BGSTREAM: buffered stream selected; WAV suspended\`,
\`BGSPOTIFY: packets received 0x...\`, followed by WAV fallback on end.
No Spotify audio success should be claimed before real hardware output
is heard and these logs confirm packet flow.

Disable all network/stream flags after the test. Keep
\`stream-key.txt\` as a private pairing value; **do not** paste it in
public bug reports.

## What BG-17 does *not* implement

- Spotify's own playback engine inside a PSP user PRX or under the GAME.
- Spotify library, album art or playlist UI in the in-game overlay.
- Spotify play/pause/next control from the PSP overlay. For now control
  Spotify on the Windows PC or via its usual phone remote features.
- Spotify-only per-process capture: until a separate audio endpoint is
  chosen, Windows loopback also includes other system sounds.
- Guaranteed uninterrupted audio over congested 802.11b Wi-Fi; packet
  losses/overruns are counted but no adaptive codec or FEC is used.
- Permanent PRX unloading/restarting while the game is active; restart
  the GAME for another manual companion launch if the sender stops.

The native PSP-only Spotify decoder/session integration remains a
separate engineering task. Reusing the standalone EBOOT's Media Engine
decoder inside an arbitrary running game is unsafe without substantial
isolation work. BG-17 explicitly avoids touching the Media Engine.


## Hardware validation (30 Nov 2026)

After compiling BG-17's USER PRX on Windows, the user completed the
Windows-side setup (NumPy 2.5.5, SoundCard 0.4.6), packet framing self-test
PASS, and six unit tests PASS. The Windows audio capture device chosen was
`A27 (NVIDIA High Definition Audio)`, default Windows output. The setup
used the PSP's previously observed LAN address `192.168.1.6` and the
manual SELECT+START+SQUARE network launch while a game was running.

**Direct user observation:** \"Geldi Psp den ses çavuş başarılıyız\" —
the live Spotify audio **was audible through the PSP**. This confirms the
first end-to-end real Spotify Desktop -> Windows capture -> LAN -> USER PRX
-> shared PCM ring -> GAME audio path under the reported setup.

Not yet verified in this session: whether all game control/input remains
fully responsive over long periods, network loss recovery and resulting
WAV fallback, latency metrics, sustained streaming stability, and full
PSP-only (no PC) Spotify playback. No claim of native Spotify decoding in
GAME mode. Keep the sender running for the stream; Ctrl+C ends it.


## Gameplay and streaming coexistence confirmation

Following the initial audible Spotify stream success, the user confirmed
that Metal Slug remained normally playable while Spotify music continued.
The user reported no noticeable gameplay slowdown, interruption or music
problem during the session (30 Nov 2026). This upgrades the BG-17 hardware
acceptance from **audio heard** to **audio and gameplay coexist successfully
in the observed session**. Longer sessions, other games, network recovery,
and independent PSP-only Spotify decoding remain unverified.
