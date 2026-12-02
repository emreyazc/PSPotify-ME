# BG-20: PSPotify XMB selection -> native GAME Spotify (experimental)

> **SAFETY HOLD — 2 December 2026 (PSP-3000):** The initial BG-20
> automatic network startup coincided with a complete PSP shutdown as
> Metal Slug Anthology moved from its opening graphics to the game menu.
> No reproducible root cause has been established without device logs.
> **Automatic GAME network startup has been disabled in source commit
> `e124488`.** Playlist selection is preserved, but network playback
> must now be requested manually with SELECT+START+Square **only after
> the game has finished loading**. Existing installed BG-20 binaries are
> NOT automatically fixed by a Git commit. Restore previous device
> snapshot first; don't retry the auto-loading build.
>
> Backups confirmed by user:
> `bg19-backups/20261202_231737` (previous GAME/USER) and
> `bg20-eboot-backups/20261202_231737` (previous EBOOT).
> Before starting any GAME again, collect
> `E:/SEPLUGINS/pspotify_bg/status.log` and, if available,
> `E:/SEPLUGINS/pspotify_bg/net-worker.log`.
> Logs can establish how far the startup got, but absence of a log
> is not evidence of successful initialization.
>
## Target experience

1. Launch the ordinary PSPotify ME EBOOT from the PSP XMB, sign in as usual.
2. In **Playlists / My Playlists** highlight a playlist and press Triangle.
   Choose **Use for game music**. Or, while browsing **Liked Songs**,
   highlight a song, Triangle -> **Use Liked Songs for games**.
3. START quits EBOOT cleanly back to the XMB. Start any compatible PSP game.
4. **Safety mode:** after the game's main menu has loaded, explicitly press
   SELECT+START+Square to start the native BG Spotify USER PRX using the
   chosen playlist. There is **no automatic** startup in the corrected
   source. The in-game BG menu can still control playback.
5. To disable automatic Spotify on future game starts, use
   **Disable game auto music** from either EBOOT context menu.

**This is not yet gapless continuous playback across EBOOT -> XMB -> GAME.**
PSP loadexec unloads the EBOOT USER session. On first implementation the
GAME worker reinitializes Wi-Fi, signs in independently with the EBOOT's
existing paired credentials, and resumes the SELECTED PLAYLIST from its
first track. No private credentials are ever transferred. After background
re-login, the track/audio stream behaves as in BG-19 (which was heard on
PSP-3000 while Metal Slug Anthology was running).

This follows ARK's separate VSH (XMB) and GAME plugin runlevels. An eventual
true continuous session would require a proven persistent service across
loadexec and a carefully managed network/audio lifecycle; that is a
separate firmware-level research task, **not a feature of this release**.

## Source and safety contract

- Shared ASCII handoff:
  `ms0:/seplugins/pspotify_bg/selected-playlist.txt`
- Accepted file values: `LIKED\n`, `PLAYLIST <22-base62-id>\n`, `OFF\n`.
- `spotify/ui.c`: writes a validated source choice using a normal PSP
  Memory Stick file; never modifies the paired `spotify.cfg`.
- `background/pspotify_bg.c`: after the shutdown incident, **never starts
  native networking automatically**. The playlist selection may be logged,
  but only the original SELECT+START+Square GAME chord can launch the
  network module once the user confirms the game menu has loaded.
- `background/native_worker/native_runner.c`: reads that source only
  AFTER authenticating from the paired EBOOT configuration. Playlist IDs
  use existing `spotify_sp_tracks()`; native memory cap is unchanged.
  At present the selected playlist's **first up to 20 playable tracks**
  are considered. Very large playlists may still exceed the native
  spclient response buffer; future paged loading is planned.
- With NO handoff selection, a manual SELECT+START+Square still starts
  the previous BG-19 behavior (native-tracks.txt, else Liked Songs).
  OFF disables *autostart*, not that explicit manual trigger.
- Existing BG-19 `pause-game.txt=0` remains required for safety.
  Never suspend all USER threads while native Spotify is playing.
- Normal GAME menu (L+R+Triangle) remains optional. The user can control
  Spotify with the existing menu, but the nested GAME+BG menu stutter is
  **not proven fixed**; avoid opening both menus simultaneously until
  separately validated.
- ARK Force +16MiB/high memory remains necessary for the tested setup.

## Build (Windows host; PSPDEV Docker)

This stage modifies **both** EBOOT and GAME/native PRX, so build all three.
The scripts are experimental and do not overwrite the PSP during build:

```powershell
cd D:\Projects\PSPotify-ME
git pull --ff-only origin feature/bg19-native-spotify
.\tools\build_bg20_eboot.ps1
.\tools\build_bg19_native.ps1
.\tools\build_bg19_game.ps1
```

`build_bg20_eboot.ps1` uses the Windows host Python for the pinned
source/font preparation; a single Docker invocation compiles and installs
both pinned Media Engine dependencies inside that temporary container,
then compiles EBOOT. It creates `build-bg20/EBOOT.PBP`.
**Any build failure means DO NOT INSTALL; use the compile log.**
No build command edits the PSP's `spotify.cfg`.

Exit PSPotify and any game before USB mounting PSP as E:.
Install the paired GAME/USER plugins with the existing snapshot installer,
then install the EBOOT separately:

```powershell
.\tools\install_bg19_native.ps1
.\tools\install_bg20_eboot.ps1
```

`install_bg20_eboot.ps1` backs up the device's **existing**
`E:\PSP\GAME\CAT_Araclar\PSPOTIFY\EBOOT.PBP`, copies the experimental
EBOOT with SHA-256 verification and does not touch any Spotify credentials,
user settings, or normal installed themes. Previous EBOOT recovery:

```powershell
.\tools\restore_bg20_eboot.ps1
```

Previous installed native GAME/USER recovery is separate:

```powershell
.\tools\restore_bg19_previous.ps1
```

**DO NOT** confuse these with the very first BG-18 fallback snapshot.

## Hardware acceptance checks

1. Standalone PSPotify EBOOT opens exactly as before and still signs in
   with the pre-existing account automatically; no new QR pairing.
2. Open Playlists -> select a list -> Triangle -> Use for game music.
   Check the EBOOT toast. After exiting to XMB, USB inspect the selection
   file (contains an ordinary playlist id, NOT credentials).
3. Do NOT repeat the initial auto-start crash scenario. Restore the previous
   working PRX snapshot first. After investigating the saved logs, a
   recompiled safety build may be tested only with manual initiation
   **after** the game has reached its own menu.
4. Verify next/previous/pause/resume from the BG GAME menu while the
   **game's own pause menu is closed**.
5. EBOOT -> Triangle -> Disable game auto music -> GAME: confirm that the
   selected playlist handoff is disabled. In safety mode, no GAME auto
   startup occurs regardless of selection; manual chord remains available.
6. On failure, collect (no credentials):
   `E:\SEPLUGINS\pspotify_bg\status.log`
   `E:\SEPLUGINS\pspotify_bg\net-worker.log`
   Do not perform repeated power-off/crash tests.
7. Try another game only after the first set passes. Some games will not
   support simultaneous high-memory WLAN+Spotify; fail closed rather than
   force a low-memory session.

**Status:** User confirmed all three BG-20 files compiled and installed,
followed by PSP-3000 power-off during game-menu transition. Hardware success
is NOT established. Commit `e124488` removes automatic startup from GAME
source only; rebuilding and reinstalling it is NOT the immediate action.
Restore the previous working backups and review crash logs first.


## BG-20 SAFE hardware update (3 December 2026)

- PSP-3000 + ARK-5 + Metal Slug Anthology: manual SELECT+START+Square
  starts native Spotify after the game has loaded; selecting playlist
  `0H4QrgKVCWw2ret4UDjoGC` through the EBOOT was confirmed to play
  songs from the selected list. The crash-inducing GAME boot autostart
  remains disabled. 
- Some Spotify playlist tracks returned -1 from resolution. The native
  worker now skips failed entries only for explicitly selected XMB queues,
  ending after one full consecutive failed pass rather than aborting the
  whole playlist after the first bad track; verified on hardware.
- Known open issue: the Spotify stream sounds steady during actual gameplay,
  stutters while the game's **own** pause/menu is open (without the PSPotify
  overlay), and immediately recovers when the game menu closes. Root cause
  undetermined: audio-channel contention, GAME worker scheduling and
  native decode starvation remain hypotheses.
- Experimental optional instrumentation (commit `e7fde96`): set ASCII
  `1` in `ms0:/seplugins/pspotify_bg/audio-diag.txt` and install a freshly
  compiled GAME PRX. During streaming the GAME audio worker writes one
  `BGDIAG` line approximately every 5 seconds to `status.log` including
  min ring fill, underrun/overrun deltas, maximum time between audio submits,
  and maximum blocking audio-call duration. This is a diagnostic build,
  not a playback fix; filesystem logging itself may disturb timing.
  Remove the file (or set 0) and restart the game to disable it.
  Keep the already confirmed working GAME/USER PRX pair backed up.

## Host build troubleshooting: Windows PSPDEV Docker

Verified by user on Windows Python 3.13: `fonttools 4.69.1` can subset
all Inter text/icon assets successfully. The first EBOOT build stopped
before C compilation due to CRLF in the Docker /bin/sh script; the
PowerShell wrapper now runs an LF-normalized temporary copy. The next
configure stopped in CMake's `FindPackageHandleStandardArgs`, and
Windows PowerShell 5.1's `$ErrorActionPreference = Stop` truncated stderr
at the first native command error.

Source inspection of both pinned ME patches established that their
`CMakeLists.txt` explicitly called `find_package(Python3 REQUIRED
COMPONENTS Interpreter)`; PSPDEV's container may not have Python3,
even though it provides CMake and psp-gcc. The BG-20 build now stages
separate copies of these already-patched sources under
`.deps/bg20-stage/{custom-core,safe-task}`, replaces only the CMake/Python
PRX embedding generator with a pure CMake script, and compiles these
staged copies. The original pinned dependency clones and their patches
are NOT modified. The Windows PowerShell build wrapper captures complete
stdout+stderr to `bg20_eboot_compile.log` and shows the last 100 lines
if compilation fails, before raising a controlled failure.

**Status**: these fixes are source changes. A complete PSPDEV EBOOT
cross-build is still NOT hardware/compiler verified. If CMake still fails,
use the complete `bg20_eboot_compile.log` rather than guessing the missing
package; do not install an EBOOT without a verified build.
