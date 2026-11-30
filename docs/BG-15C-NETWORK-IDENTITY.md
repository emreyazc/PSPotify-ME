# BG-15C — Connected Wi-Fi diagnostics

Source changed: `background/net_worker/net_worker.c` only.
The verified BG-14I GAME PRX, overlay, audio and manual network trigger
are unchanged. BG-15B's direct-IP, time-bounded HTTP diagnostic remains
unchanged.

## Motivation

The previous log showed saved profile `0x00000003` and
`BGNET: profile connected and GOT_IP`. That proves APCTL reported that it
obtained an IP address; it does not identify the SSID or prove public
internet/HTTP availability.

The real test network is the user's **separately configured PSP Wi-Fi
network on the home router**, **not a phone hotspot**.

## Live APCTL values after GOT_IP

New log fields:

- `BGNET: connected saved profile 0x00000003`
- `BGNET: connected SSID ...`
- `BGNET: assigned IP ...`
- `BGNET: gateway ...`
- `BGNET: primary DNS ...`

For already connected APCTL state, instead log
`BGNET: using pre-existing APCTL connection`.

Values come from `sceNetApctlGetInfo`, not simply the saved network
configuration. `SSID_LENGTH` is used when valid; the SSID is clamped to
32 bytes, and connection information is logged only on `GOT_IP`.
The IP, gateway and primary DNS fields are clamped to their SDK-defined
16-byte buffers. Embedded control characters are replaced in log lines.
The logger does **not** read or record wireless keys, proxy credentials
or access-point MAC addresses.

The SSID is stored unescaped if it contains non-ASCII printable bytes.
Log files should still be treated as private, as network names and
local IP addresses reveal local network metadata. Depending on the
firmware/connection, individual `sceNetApctlGetInfo` calls can fail
and will report an error instead; the worker continues normally.

## Build and validation

```powershell
cd D:\Projects\PSPotify-ME
git pull --ff-only origin feature/background-audio-prx
if ($LASTEXITCODE -ne 0) { throw "Git pull failed" }
docker run --rm `
  -v "D:\Projects\PSPotify-ME:/workspace" `
  -w /workspace/background/net_worker `
  pspdev/pspdev:latest sh -c 'make clean && make -j4'
if ($LASTEXITCODE -ne 0) { throw "Build failed; do not deploy" }
```

Back up and replace only PSP
`E:\SEPLUGINS\pspotify_bg\pspotify_bg_net.prx`; do not change
`pspotify_bg.prx`. Verify hash. Build/runtime are **not yet verified**
for this update.

A single manual network launch after GAME starts suffices to confirm
the additional five log lines. No need to repeat earlier BG-14I tests.
Leave network flags off between diagnostic runs.

## Interpretation

`GOT_IP` demonstrates successful local link and IP acquisition
according to APCTL, **not** that outbound TCP port 80 is reachable.
If the private router network works but public 1.1.1.1:80 times out,
compare gateway, DNS and an isolated LAN HTTP endpoint before assigning
the cause to PSP networking or modifying GAME hooks.
