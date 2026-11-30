#!/usr/bin/env python3
"""BG-17: Stream the audible Spotify Desktop output from Windows to PSP-3000.

Captures the chosen Windows output *loopback* (WASAPI SoundCard) and sends
the samples to the PSP on the same trusted home network. Spotify stays
authenticated in Spotify Desktop. No Spotify credentials, decryptors,
browser tricks, DRM bypass, recordings or saved audio files.

WARNING: A loopback contains *all* sound routed to the chosen Windows
output, not only Spotify. Use Windows per-app audio routing to isolate it.
Requires the computer to be running while playing on the PSP.
"""
from __future__ import annotations

import argparse
import ipaddress
import select
import secrets
import socket
import struct
import sys
import threading
import time

from spotify_remote_controls import (
    HEARTBEAT_MAGIC, NAMES, parse_control, send_windows_media_key,
)

RATE = 44100
CHANNELS = 2
FRAMES_PER_PACKET = 256
CAPTURE_FRAMES = 1024
PORT = 19116
HEADER = struct.Struct("!4s8sIHH")
MAGIC = b"PSA1"


def make_packet(key: bytes, sequence: int, frames: int, pcm: bytes) -> bytes:
    if len(key) != 8 or not 1 <= frames <= FRAMES_PER_PACKET:
        raise ValueError("Invalid key or packet frame count")
    if len(pcm) != frames * CHANNELS * 2:
        raise ValueError("PCM payload must contain signed stereo 16-bit frames")
    return HEADER.pack(MAGIC, key, sequence & 0xFFFFFFFF, frames, 0) + pcm


def self_test() -> None:
    key = bytes.fromhex("1122334455667788")
    payload = bytes(256 * CHANNELS * 2)
    packet = make_packet(key, 123, FRAMES_PER_PACKET, payload)
    assert len(packet) == 1044
    assert HEADER.unpack(packet[: HEADER.size]) == (MAGIC, key, 123, 256, 0)
    assert packet[HEADER.size :] == payload
    print("BG-17 packet framing: PASS")



def remote_controls_worker(
    sock: socket.socket,
    address: tuple[str, int],
    key: bytes,
    stop: threading.Event,
) -> None:
    """Independent of WASAPI capture: PAUSE cannot block RESUME controls.

    Heartbeats from the same ephemeral audio UDP socket retain the user's
    in-GAME PCM session during an arbitrarily long Spotify pause, even if
    Windows loopback record() waits for a new audio event.
    """
    previous_sequence: int | None = None
    last_heartbeat = time.monotonic()
    heartbeat = HEARTBEAT_MAGIC + key  # 12 authenticated bytes
    while not stop.is_set():
        try:
            if select.select([sock], [], [], 0.1)[0]:
                packet, origin = sock.recvfrom(128)
                parsed = parse_control(
                    packet, key, origin[0], address[0], previous_sequence,
                )
                if parsed is not None:
                    seq, cmd = parsed
                    previous_sequence = seq  # replay guard before OS action
                    try:
                        send_windows_media_key(cmd)
                        print(f"BG-18 media control from PSP: {NAMES[cmd]}", flush=True)
                    except OSError as exc:
                        print(f"BG-18 media key failed: {exc}", file=sys.stderr)

            now = time.monotonic()
            if now - last_heartbeat >= 1.0:
                sock.sendto(heartbeat, address)
                last_heartbeat = now
        except OSError as exc:
            if not stop.is_set():
                print(f"BG-18 control connection error: {exc}", file=sys.stderr)
            return


def main() -> int:
    ap = argparse.ArgumentParser(
        description="PSPotify BG-17: Windows Spotify output -> PSP gameplay audio"
    )
    ap.add_argument("--psp-ip", help="PSP's current IPv4 address, e.g. 192.168.1.6")
    ap.add_argument("--key", help="Same 16 hex digits as PSP stream-key.txt")
    ap.add_argument("--device", help="Windows output name or ID; defaults to active output")
    ap.add_argument("--list-devices", action="store_true", help="List Windows loopback outputs")
    ap.add_argument("--self-test", action="store_true", help="Validate the UDP packet format only")
    args = ap.parse_args()
    if args.self_test:
        self_test()
        return 0

    if not args.list_devices:
        if not args.psp_ip or not args.key:
            ap.error("--psp-ip and --key are required for live streaming")
        try:
            target_ip = ipaddress.IPv4Address(args.psp_ip)
            key = bytes.fromhex(args.key)
        except ValueError as exc:
            ap.error(f"Invalid IP or 16-digit hex pairing key: {exc}")
        if len(key) != 8:
            ap.error("--key must contain exactly 16 hexadecimal digits")
        if not target_ip.is_private:
            ap.error("PSP destination must be a private LAN IPv4 address")
    else:
        target_ip = None
        key = b""

    try:
        import numpy as np
        import soundcard as sc
    except ImportError:
        print("Install dependencies: py -m pip install -r tools/spotify_live_requirements.txt",
              file=sys.stderr)
        return 2

    devices = [d for d in sc.all_microphones(include_loopback=True)
               if getattr(d, "isloopback", False)]
    if args.list_devices:
        for d in devices:
            print(f"Loopback: {d.name} | id={d.id}")
        speaker = sc.default_speaker()
        print(f"Default output: {speaker.name if speaker else 'none'}")
        return 0

    device = None
    if args.device:
        for d in devices:
            if args.device.casefold() in d.name.casefold() or args.device == d.id:
                device = d
                break
        if device is None:
            print("Loopback output not found; use --list-devices", file=sys.stderr)
            return 2
    else:
        speaker = sc.default_speaker()
        if speaker is None:
            print("No default Windows audio output", file=sys.stderr)
            return 2
        for d in devices:
            if d.id == speaker.id or d.name == speaker.name:
                device = d
                break
        if device is None:
            print("No loopback for default output; run --list-devices", file=sys.stderr)
            return 2

    print(f"Capturing Windows output: {device.name}")
    print(f"Sending LIVE PCM16 {RATE} Hz stereo to {target_ip}:{PORT}")
    print("Start playback in Spotify Desktop, then start the PSP in-game stream.")
    print("NOTE: Any other audio on this Windows output is also transmitted.")
    print("Ctrl+C stops the sender; the PSP falls back to its WAV playlist.")
    print("BG-18 controls: PSP NEXT/PREV/PAUSE buttons drive Windows media keys.")
    address = (str(target_ip), PORT)

    sequence = secrets.randbits(32)
    packets_sent = 0
    last_status = time.monotonic()
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    controls_stop = threading.Event()
    controls_thread = threading.Thread(
        target=remote_controls_worker,
        args=(sock, address, key, controls_stop),
        daemon=True,
        name="pspotify_bg18_remote",
    )
    controls_thread.start()
    try:
        # SoundCard/WASAPI records float PCM and resamples to 44100 Hz if
        # supported by the output device. Use modest 1024-frame chunks.
        with device.recorder(samplerate=RATE, channels=CHANNELS,
                             blocksize=CAPTURE_FRAMES) as recorder:
            while True:
                block = recorder.record(numframes=CAPTURE_FRAMES)
                if block is None or not len(block):
                    continue
                block = np.asarray(block, dtype=np.float32)
                if block.ndim == 1:
                    block = np.column_stack((block, block))
                elif block.ndim == 2 and block.shape[1] == 1:
                    block = np.repeat(block, 2, axis=1)
                elif block.ndim != 2 or block.shape[1] < 2:
                    raise RuntimeError(f"Unexpected loopback audio shape: {block.shape}")
                else:
                    block = block[:, :2]
                pcm = np.asarray(
                    np.clip(block, -1.0, 1.0) * 32767.0,
                    dtype="<i2",
                    order="C",
                )
                data = pcm.tobytes()
                total_frames = len(pcm)
                for offset in range(0, total_frames, FRAMES_PER_PACKET):
                    frames = min(FRAMES_PER_PACKET, total_frames - offset)
                    payload = data[offset * 4 : (offset + frames) * 4]
                    packet = make_packet(key, sequence, frames, payload)
                    sock.sendto(packet, address)
                    sequence = (sequence + 1) & 0xFFFFFFFF
                    packets_sent += 1
                # The remote listener runs independently of WASAPI capture.
                now = time.monotonic()
                if now - last_status >= 5.0:
                    print(f"Live streaming; UDP packets sent: {packets_sent}", flush=True)
                    last_status = now
    except KeyboardInterrupt:
        print("\nSpotify audio sender stopped.")
    finally:
        controls_stop.set()
        controls_thread.join(timeout=1.0)
        sock.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
