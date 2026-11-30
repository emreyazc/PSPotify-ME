# BG-15B — Bounded, nonblocking HTTP diagnostic

**Status:** Source committed for PSP SDK build. Neither successful cross-compilation
nor physical PSP-3000 / ARK-5 runtime has been verified as part of this commit.
The stable BG-14I GAME PRX is **unchanged**.

## What the deep review found

BG-15A had a certain compile-time regression: `rc` was used after the DNS
block that had declared it was removed. More seriously, its blocking
`sceNetInetConnect` could stall even with send/receive timeouts configured.

## What changed

- User-mode network worker **only**. No change to GAME, overlay, audio hooks
  or the manual SELECT+START+SQUARE launch.
- Independent `net-loader.txt`, `net-worker-enable.txt`, and
  `http-probe.txt` gates remain.
- Plain HTTP direct IPv4 `1.1.1.1:80`, `Host: one.one.one.one`; **no DNS**,
  TLS, Spotify authentication or audio bytes. Any full HTTP/1.x status line
  confirms an HTTP response, **not** Spotify support or trusted internet.
- Declare `int rc` explicitly.
- Enable `SO_NONBLOCK` before `connect()` and use
  `sceNetInetPoll` (100ms maximum slices), followed by `SO_ERROR`
  to confirm connect readiness.
- **5s connect phase** and **5s shared HTTP send phase + 5s receive phase**.
  `sceNetInetSend/Recv` remain nonblocking, with a small retry delay after
  a transient -1 response. The 45-second overall worker budget is checked
  throughout. `SO_SNDTIMEO/SO_RCVTIMEO` remain an additional fallback,
  using PSP's 4-byte microsecond counter.
- Set `remote.sin_len` explicitly; link target and Host header remain paired.
- Receive up to 127 bytes with repeated recv until CRLF status line completes.
  No response body is persisted or logged.
- Session start marker in append-only log and cleanup return-code diagnostics
  for all owned net services/unloaded utility modules.
- Preserve BG-14I's ownership checks, teardown order, and **no forced PRX
  unload or kernel supervisor thread**.

**Important caveat:** The PSP's socket/firmware implementation and PSP
`sceNetInetPoll` on this exact device still require physical verification.
Short polls bound intended *socket readiness* waits, but cannot make an
absolute hardware-level guarantee that every OS call returns in finite time.
The service init/teardown APIs are also not interruptible by these deadlines.

The chosen public IP is a Cloudflare DNS-service address, **not a guaranteed
plain-HTTP test contract**; a failure on port 80 is not proof of missing
internet. A controlled LAN HTTP server is the next isolation alternative if
this public endpoint fails.

## Build / deployment

On the Windows PC:

```powershell
cd D:\Projects\PSPotify-ME
git pull --ff-only origin feature/background-audio-prx
docker run --rm `
  -v "D:\Projects\PSPotify-ME:/workspace" `
  -w /workspace/background/net_worker `
  pspdev/pspdev:latest sh -c 'make -j4'
if ($LASTEXITCODE -ne 0) { throw "BG-15B build failed: DO NOT DEPLOY" }
```

**Do not copy** an older PRX if the build fails. Back up the PSP's
`E:\SEPLUGINS\pspotify_bg\pspotify_bg_net.prx` before deploying only
`background/net_worker/pspotify_bg_net.prx`.
Do **not** replace `pspotify_bg.prx` (working BG-14I).

## One physical test / expected outcomes

1. Enable `net-loader.txt=1`, `net-worker-enable.txt=1`,
   `http-probe.txt=1`; other loader flags 0.
2. Stop USB; turn PSP WLAN switch ON; connect via available phone hotspot.
3. Metal Slug Anthology: verify music and overlay, start gameplay, close
   overlay, press SELECT+START+SQUARE **once**.
4. Keep playing for ~60–65 seconds if responsive. Stop on freeze; do not
   repeat a freezing experiment.
5. Exit normally and capture the *latest* net-worker.log section, ideally
   starting from `BGNET: session start t_us`.

Expected when public HTTP works:

```text
BGNET: session start t_us 0x...
BGNET: profile connected and GOT_IP
BGHTTP: BG-15B direct-IP probe 1.1.1.1:80; DNS skipped
BGHTTP: socket nonblocking enabled
BGHTTP: TCP connect starting (nonblocking)
BGHTTP: initial connect errno 0x...
BGHTTP: TCP connected port 80
BGHTTP: request sent; awaiting status line
BGHTTP: HTTP response status 0x000000C8
BGHTTP: HTTP response received; reachability verified
BGHTTP: probe finished
BGNET: 45s lifetime reached; autonomous cleanup
BGNET: cleanup sequence completed; errors 0x00000000
```

The initial connect can also succeed immediately (no initial errno log).
The HTTP status 200 (0xC8) is an **example**, other valid HTTP codes count.
Connection timeout/poll error without freeze is also a **valid bounded
diagnostic result**, not an internet failure conclusion.

After test, set all three probe/worker flags to 0.

## Rollback

Restore the most recent verified pre-test `pspotify_bg_net.prx.bak_...`
network-module backup, leave `pspotify_bg.prx` untouched and turn the three
network flags to `0`. The previous tested BG-14I networking state was stable
with a small, brief initial stutter. No need to run another GAME test simply
to compare earlier stages.

## Next work

If public HTTP fails, test a controlled IP-only local HTTP server on the
same LAN/hotspot (provider routing is then removed as a variable).
Only after TCP/HTTP is proven should DNS be probed as its own separate
opt-in, with before/after logs for ResolverCreate, StartNtoA, ResolverDelete.
HTTPS/Spotify streaming is a separate engineering and platform-policy question.
