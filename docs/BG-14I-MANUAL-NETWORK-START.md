# BG-14I — Manual-only in-game network preflight

**Status:** source change committed; PSP build and hardware behavior not yet verified.

BG-14G and BG-14H froze Metal Slug Anthology before its main menu during Wi-Fi-enabled boots. BG-14H without Wi-Fi flags passed game/music/overlay tests; manual rollback restored the BG-14F known-good PRX on the user's PSP. BG-14F demonstrated profile fallback and GOT_IP, not reliable coexistence or cleanup.

## Scope
- `bg_user_loader_start()` during GAME boot is **canary only**. It does not read the network enable flag to decide network startup.
- When the PSP game has already reached a stable menu or gameplay, use **SELECT + START + SQUARE** simultaneously with the PSPotify overlay closed. The BG audio worker logs `BGLOAD: manual network chord received in GAME` then makes a one-shot attempt to load the network user PRX, gated by BOTH `net-loader.txt=1` and `net-worker-enable.txt=1`.
- No timer kernel supervisor, no network PRX in-game force-unload. User worker still has BG-14H's autonomous 45-second network-resource cleanup. It may remain resident until GAME teardown.
- Holding the chord does not retrigger repeatedly; pressing again after a successful start logs that a PRX is already loaded.
- The game may also receive the chord; test only after its menu has fully loaded, with a game that tolerates these keys.
- `user-loader.txt` must be 0; `net-probe.txt` must be 0. Existing overlay music/menu controls remain intact.
- **This isolates load timing; it does not guarantee that a PSP GAME can coexist with the network modules.** Freeze/crash remains possible. The test is deliberately experimental.

## Staged test
1. Build BOTH `background` and `background/net_worker` PRX via PSP SDK Docker. Back up previous good on-device PRX and both network PRX files. Verify copied file hashes.
2. With all network flags 0, confirm GAME starts, music and overlay controls are unchanged. No extra tests required if no functionality changed unexpectedly.
3. Set `net-loader.txt=1`, `net-worker-enable.txt=1`, `user-loader.txt=0`, `net-probe.txt=0` before USB disconnect. With these flags on, launching GAME alone **must NOT initialize Wi-Fi**.
4. Start Metal Slug Anthology, reach its menu and verify music. Only then optionally press SELECT+START+SQUARE once with the PSPotify overlay closed. Observe for up to ~60 seconds, unless unstable.
5. After returning to USB, obtain only newly appended status/net logs. Expected initial marker: `BGLOAD: network auto-start disabled; manual chord required`; before user action, no `BGLOAD: loading user network PRX`. After manual trigger: `BGLOAD: manual network chord received in GAME`, `BGNET: autonomous 45s network preflight enabled`. GOT_IP and `BGNET: 45s lifetime reached; autonomous cleanup` are separate observations.
6. Turn network flags back to 0 immediately after test. If freeze/crash, restore verified known-good GAME PRX `pspotify_bg.prx.bak_20261130_213309` and preserve log files. Do not keep auto-testing.

## Acceptance criteria
- **Boot separation:** with network flags enabled, GAME launches with no network PRX startup until manual chord.
- **Manual launch:** exactly one manual request (and network PRX startup) is logged after in-game trigger.
- **Network safety:** no freeze, game music/menu remain usable, network user worker cleans its network resources. Do not claim pass unless logs prove it.
- Not validated: full Internet reachability, PRX unload, Spotify streaming.
