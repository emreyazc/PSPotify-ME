# BG-16 — In-game PCM streaming bridge (stage A)

**Scope:** a concrete reusable PCM producer/consumer component has been added.
It is **not yet wired into either PSP PRX**, and it does **not yet play
Spotify while a GAME is running**. The existing hardware-tested GAME and
user-network PRXs are **unchanged**.

## The actual goal

Move already-decoded PCM stereo frames from a playback producer to the
existing `background/pspotify_bg.c` game-time output sink, without putting
Spotify HTTP, TLS, AES, Vorbis decoding or network waits inside the GAME
audio callback/worker.

Current architecture:

```text
Spotify session / fetch / decrypt / decode  [future user-mode adaptation]
                    |
                    v
         bg_stream_ring_push()       [implemented here]
                    |
    262,144 bytes of 16-bit stereo PCM
    one producer / one consumer / SPSC
                    |
                    v
         bg_stream_ring_pop()        [implemented here]
                    |
                    v
 Existing GAME plugin audio output   [integration pending]
```

The current PSPotify ME EBOOT already supports full Spotify playback when
running **as an app**. It does not stay running as an EBOOT when a GAME is
started. Its `spotify/player.c` currently uses a Media Engine Vorbis decode
path, which may conflict with the target GAME's own Media Engine use. Do not
simply initialize that dispatcher or patch the ME from the GAME plugin.
The networking and PCM sink stages must remain isolated and independently
opted-in until real hardware compatibility is verified.

## Implemented in stage A

- `background/bg_stream_ring.h`: explicit ABI for a shared stereo
  44.1 kHz signed PCM ring. 65,536 frames = 262,144 PCM bytes,
  1.486 seconds capacity. Suggested start threshold 22,050 frames (0.5 sec).
- `background/bg_stream_ring.c`: allocation-free and IO-free
  producer `bg_stream_ring_push` and consumer `bg_stream_ring_pop`
  with circular wrap, partial writes, underrun silence padding, EOS and
  fixed-format/header checks. Writes do not overwrite buffered audio.
- GCC full memory barriers before publishing producer/consumer counters.
  Intended for the PSP's single-core MIPS + two independently scheduled
  tasks, but shared-memory/partition and module hand-off are **not yet
  hardware verified**. No Media Engine sharing or DMA cache coherence
  assumptions are made by this stage.
- Host unit tests and concurrent producer/consumer stress test.

## Tests completed on host

```sh
cc -std=c99 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined \
   -o /tmp/bg_ring_test background/bg_stream_ring.c \
   background/tests/test_bg_stream_ring.c
/tmp/bg_ring_test

cc -std=c99 -O2 -Wall -Wextra -Werror -pthread \
   -o /tmp/bg_ring_threads background/bg_stream_ring.c \
   background/tests/test_bg_stream_ring_threads.c
/tmp/bg_ring_threads
```

Both tests passed on a Linux host (normal, full-capacity, overwrite
protection, partial pop/zero padding, wrap, EOS and 250,000 consecutive
producer/consumer frames). These host results do not establish
PSP-specific user/kernel memory access or game-audio behavior.
These new source files are **not yet included in PRX Makefiles**, by
design; no device build/test is necessary at stage A.

## Next two engineering tasks

1. **Stage B: opt-in inter-module bridge.** Allocate ring in the PSP
   USER partition; pass its pointer/ABI to the manually started
   user-network companion; validate before use. Wire the GAME output to
   choose ring PCM only after buffering; retain WAV fallback and existing
   volume/menu controls. Preserve the verified BG-14I boot behavior.
2. **Stage C: real playback producer.** Adapt the existing Spotify player
   as a user-mode music producer, or a safe decode alternative, to write
   PCM into the ring. Session management, track data and account
   authorization are not equivalent to audio playback. Avoid starting a
   second Media Engine dispatcher while a GAME owns the ME. Test
   concurrency and account/runtime compatibility before exposing it.

No standalone HTTP reachability server is required to test the ring's
algorithm. A simulated producer is sufficient for unit testing, but not
for claiming real Spotify playback.

## Operational safety

Until there is a real PCM producer and a verified end-to-end GAME build,
**do not replace** PSP's `pspotify_bg.prx` or
`pspotify_bg_net.prx` for stage A. Continue using the existing verified
BG-14I GAME and BG-15C network modules with network flags disabled when
not testing.
