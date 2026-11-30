# BG-16B — GAME/user PCM bridge, first end-to-end audio path

**Status (30 Nov 2026): BG-16B built and hardware-tested on PSP-3000.**
Both GAME and USER PRXs compiled with the PSP SDK without reported
warnings. Both were backed up and deployed, then a single game-time
PCM bridge test was completed. The player reported *no audible music
interruption* during source switching or WAV fallback. This validates
the bridge proof of concept; it does **not** yet prove a Spotify stream
can run during the game or that all audio-driver error conditions are
resolved.

## What has been built

GAME PRX (new code only activated by `stream-mode.txt=1`):
- Allocate a 262 KB PCM ring in PSP **USER** memory after the *manual*
  SELECT+START+SQUARE chord, never during GAME startup.
- Pass a typed, copied `BgStreamLaunch` argument into the user PRX via
  `sceKernelStartModule`. On missing/invalid flag or allocation failure,
  preserve the prior BG-14I networking behavior and the existing WAV audio.
- Do **not** switch the audio source until at least 22,050 frames (~0.5 sec)
  have accumulated in the ring.
- Consume 1024-frame PCM chunks on the *existing GAME-owned audio channel*
  through existing GAME/music volume and audio hooks; network/disk work
  never runs inside this audio sink.
- On underruns, pad the block with silence instead of waiting on producer.
  At producer EOS and empty ring, resume WAV fallback.

USER PRX:
- Verify launch header/version/address range (PSP-3000 user RAM) and
  ring size before attaching the shared buffer.
- On **additional** opt-in `stream-demo.txt=1`, skip WLAN/network
  initialization; read a known-good local `music01.wav` or `music.wav`
  and feed 16-bit/44.1 kHz stereo PCM into the shared ring. This is the
  first actual user-to-GAME PCM transfer; **not Spotify** and not a new
  HTTP connectivity test. Limit producer to 30 seconds and signal EOS.
- When `stream-demo.txt=0`, retain BG-15C network behavior and HTTP
  test gating; no producer will fill the ring until actual Spotify decode
  is adapted. Existing `net-loader.txt` / `net-worker-enable.txt` opt-ins
  and manual GAME trigger remain mandatory.

## Source layout

- `background/bg_stream_ring.{h,c}`: PCM ring and launch descriptor
- `background/bg_stream_bridge.{h,c}`: GAME USER-partition allocation
- `background/pspotify_bg.c`: opt-in source switch, GAME-owned output
- `background/bg_user_loader.{h,c}`: optional module_start args
- `background/net_worker/net_worker.c`: user-mode PCM ring attachment and
  local WAV producer
- `background/net_worker/*_adapter.c`: build the shared C components
  without clobbering GAME's kernel-mode object files
- Both `background/Makefile` and `background/net_worker/Makefile`

## Cross-build (on the user's Windows system)

```powershell
cd D:\Projects\PSPotify-ME
git pull --ff-only origin feature/background-audio-prx
if ($LASTEXITCODE -ne 0) { throw "Git failed" }

docker run --rm `
  -v "D:\Projects\PSPotify-ME:/workspace" `
  -w /workspace/background `
  pspdev/pspdev:latest sh -c 'make clean && make -j4'
if ($LASTEXITCODE -ne 0) { throw "GAME PRX build failed. STOP." }

docker run --rm `
  -v "D:\Projects\PSPotify-ME:/workspace" `
  -w /workspace/background/net_worker `
  pspdev/pspdev:latest sh -c 'make clean && make -j4'
if ($LASTEXITCODE -ne 0) { throw "USER PRX build failed. STOP." }
```

Do **not** copy to PSP until the output is reviewed.

## Later: only one controlled physical verification

After successful builds, back up BOTH PSP PRXs and verify hashes before
copying. Opt in with these flags:

```
user-loader.txt=0
net-probe.txt=0
net-loader.txt=1
net-worker-enable.txt=1
http-probe.txt=0
stream-mode.txt=1
stream-demo.txt=1
pause-game.txt=0
```

Use a pre-existing PCM16 44.1 kHz WAV (`music01.wav` or `music.wav`)
that already plays under BG-14I.

Start a GAME, verify WAV + overlay, then close the overlay and press
SELECT+START+SQUARE **once**. The worker will *not* attempt WLAN in
this one source-switch test. Expect:

```
BGSTREAM: PCM ring allocated in USER partition
BGSTREAM: shared GAME PCM ring attached
BGSTREAM: USER WAV producer started (no WLAN or Spotify)
BGSTREAM: buffered stream selected; WAV suspended
BGSTREAM: PCM frames delivered to GAME ring 0x...
BGSTREAM: USER producer finished; EOS signaled
BGSTREAM: producer finished; WAV fallback
```

These statements only appear if the user PRX started and user/GAME memory
sharing works on the PSP. If the launch fails or ring is invalid, existing
WAV music must continue. If the console freezes, **do not repeat**;
restore both prior PRX backups and set `stream-mode.txt`,
`stream-demo.txt`, `net-loader.txt`, and `net-worker-enable.txt`
to `0`.

## Limitations / next work

- This stage proves PCM is *transferable* and audible while GAME is active;
  it does **not** connect the original Spotify track session, decryptor or
  Vorbis decoder. It is not a claim of Spotify streaming success.
- Normal Spotify ME runs its own standalone app and accesses the Media
  Engine. Its current code cannot simply run alongside an arbitrary GAME
  without memory/Media Engine audit. A dedicated user-mode producer and
  potentially a software decoder or constrained hardware path is needed.
- Next/previous controls currently apply to the WAV playlist; controls
  must be routed to the live producer in a later stage.
- Ring is retained for the GAME lifecycle if a user companion might still
  access it; it is not freed while the network module remains resident.
- PSP firmware, module argument handoff and memory cache behavior are not
  verified until the physical test.


## Hardware test result — BG-16B

- PSP test: GAME / USER PRXs deployed with backup timestamp
  `20261130_231022`.
- USER log: `BGSTREAM: shared GAME PCM ring attached`, followed by
  `BGSTREAM: USER WAV producer started (no WLAN or Spotify)`.
- USER producer: `0x000675C0` stereo frames = **423,360** frames at
  44,100 Hz = **9.60 seconds** of PCM delivered into the ring.
- GAME log: `BGSTREAM: PCM ring allocated in USER partition`, followed
  by `BGSTREAM: buffered stream selected; WAV suspended` and later
  `BGSTREAM: producer finished; WAV fallback`.
- User hearing test: **music never stopped** during the test.
- AUDIO warning in the same appended `status.log`:
  `BG: audio output failed channel=PCM code=0x800201B5` occurred after
  WAV fallback lines. The log contains old sessions as well, so
  exact causality is not established. Since playback was continuous,
  treat it as a follow-up diagnostic, not proof that streaming failed.
- Flags for network/stream demo were disabled by the user's log-reading
  script after the test.

**Acceptance:** shared-memory handoff, cross-module PCM transfer,
stream source selection, EOS and WAV fallback demonstrated in one
hardware session. Stable multigame compatibility and actual Spotify
playback are still untested.

## BG-17: Spotify producer integration direction

Existing `spotify/player.c` already decrypts the Spotify audio file
and turns Ogg Vorbis into PCM blocks; its `ring_push` helper currently
ultimately calls `sceAudioSRCOutputBlocking`. But the Spotify player
is linked to the **standalone EBOOT**, not the resident GAME/user PRXs.
Simply passing the EBOOT's audio buffer to the GAME module will not
work once the EBOOT has exited. The existing player also explicitly
uses `me_dispatch` / `me_collect` on the Media Engine, which may be
owned by the running game.

Next engineering work:
1. Refactor PCM delivery into an audio-sink interface, keeping existing
   standalone app playback unchanged by default.
2. Package a **user-mode** track producer that can reuse Spotify session,
   encrypted transport and audio decoding while the game is running.
   Audit RAM, TLS, PSPSDK imports and the game's Media Engine use.
3. Avoid initializing or patching the ME in the running game. Explore a
   safe software Vorbis decoder or other compatible decode path before
   enabling this feature.
4. Connect the producer to the proven `bg_stream_ring_push` sink, and
   wire track change / pause controls after first genuine Spotify PCM
   reaches GAME output.

No further generic LAN HTTP probes or duplicate WAV playback tests are
needed for the demonstrated PCM bridge. Keep all new runtime behavior
opt-in until the actual Spotify producer and ME isolation are verified.
