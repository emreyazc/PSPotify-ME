# BG-15A — DNS-free HTTP diagnostic

Status: source committed, **not yet compiled or tested on physical PSP**.

## Reason
BG-15 was stable in GAME/audio/WLAN but its last newly observed line was
`BGHTTP: probe armed; resolving example.com`; no DNS return or cleanup
was visible in that session's tail. This does **not** prove a permanent
DNS hang, but it warrants separating DNS from basic TCP/HTTP.

## Change
- The working BG-14I GAME PRX is unchanged.
- Manual network launch remains SELECT+START+SQUARE, after GAME starts.
- `http-probe.txt=1` remains the independent opt-in.
- The user worker now **skips DNS** and connects to the fixed IPv4
  `1.1.1.1`, TCP port 80 (Cloudflare public address). Sends
  `GET / HTTP/1.0` with `Host: one.one.one.one`.
- Socket send/recv timeouts are set to a 4-byte unsigned microseconds value
  (`3000000`), rather than a timeval. This follows PSP networking behavior.
- Added a log directly **before** the potentially blocking TCP connect.
- One tiny reply (max 127 bytes), only HTTP status code is logged.
- No TLS, Spotify API, credentials, content streaming, or DNS functionality.
- A valid HTTP response with **any status** verifies transport; it need not
  be HTTP 200. Captive portals may respond with redirects.
- TCP connect might still block on physical firmware; the 45-second worker
  lifetime is **not** an interrupt watchdog for synchronous system calls.
- A provider or hotspot may block plain HTTP, or the endpoint may change;
  an HTTP failure here does not prove all internet traffic is broken.

## Build
Build **only** `background/net_worker` using the PSP Docker SDK. Back up
`ms0:/seplugins/pspotify_bg/pspotify_bg_net.prx` before replacing it.
**Do not replace** the already-verified BG-14I `pspotify_bg.prx`.

## One device test
1. USB disconnect, WLAN switch on, phone hotspot available.
2. Start Metal Slug Anthology; verify GAME + WAV + overlay.
3. With overlay closed press SELECT+START+SQUARE exactly once.
4. If GAME remains responsive, continue for around 60 seconds, then exit
   normally; read the newest BGNET/BGHTTP log lines.
5. Disable `net-loader.txt`, `net-worker-enable.txt`, `http-probe.txt` to
   `0` after testing. If GAME hangs, **stop** and restore backed-up network
   PRX rather than repeatedly crashing PSP.

## Expected diagnostic sequence
```text
BGNET: profile connected and GOT_IP
BGHTTP: BG-15A DNS bypass; target 1.1.1.1:80
BGHTTP: DNS not tested in this run
BGHTTP: TCP connect starting
BGHTTP: TCP connected port 80
BGHTTP: HTTP response status 0x000000C8
BGHTTP: HTTP response received; reachability verified
BGNET: 45s lifetime reached; autonomous cleanup
BGNET: companion stopped and owned resources released
```
The HTTP code 0xC8 (200) is only an example; redirects/other statuses can
be legitimate. If TCP connect starts but never reports an outcome, further
work should isolate or bound the **connect** operation before retrying.

## Follow-up
Once transport succeeds, move DNS into a separate optional/nonblocking
diagnostic path, rather than silently turning it back on during GAME.
