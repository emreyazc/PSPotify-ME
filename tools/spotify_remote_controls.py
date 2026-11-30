"""BG-18 remote Spotify controls received on the existing audio UDP socket.

Only packets from the exact paired PSP IPv4 and using the same 8-byte
PSPotify shared LAN token are accepted. Replays are rejected by sequence.
On Windows the action is a standard system media key; Spotify Desktop
must be the active media session. No Spotify credentials or API involved.
"""
from __future__ import annotations

import ctypes
import hmac
import os
import struct
from ctypes import wintypes

CONTROL_HEADER = struct.Struct("!4s8sIHH")
CONTROL_MAGIC = b"PSC1"
HEARTBEAT_MAGIC = b"PSH1"  # key-authenticated pause/resume keepalive
CMD_PLAY_PAUSE = 1
CMD_NEXT = 2
CMD_PREV = 3
NAMES = {CMD_PLAY_PAUSE: "PLAY_PAUSE", CMD_NEXT: "NEXT", CMD_PREV: "PREV"}
VK = {CMD_PLAY_PAUSE: 0xB3, CMD_NEXT: 0xB0, CMD_PREV: 0xB1}


def parse_control(
    payload: bytes,
    paired_key: bytes,
    from_ip: str,
    expected_psp_ip: str,
    previous_seq: int | None,
) -> tuple[int, int] | None:
    if from_ip != expected_psp_ip or len(payload) != CONTROL_HEADER.size:
        return None
    try:
        magic, token, seq, cmd, flags = CONTROL_HEADER.unpack(payload)
    except struct.error:
        return None
    if magic != CONTROL_MAGIC or flags != 0 or cmd not in VK:
        return None
    if not hmac.compare_digest(token, paired_key):
        return None
    if previous_seq is not None:
        distance = (seq - previous_seq) & 0xFFFFFFFF
        if distance == 0 or distance >= 0x80000000:
            return None
    return seq, cmd


class _KEYBDINPUT(ctypes.Structure):
    _fields_ = [
        ("wVk", wintypes.WORD),
        ("wScan", wintypes.WORD),
        ("dwFlags", wintypes.DWORD),
        ("time", wintypes.DWORD),
        ("dwExtraInfo", ctypes.c_size_t),
    ]


class _MOUSEINPUT(ctypes.Structure):
    _fields_ = [
        ("dx", wintypes.LONG),
        ("dy", wintypes.LONG),
        ("mouseData", wintypes.DWORD),
        ("dwFlags", wintypes.DWORD),
        ("time", wintypes.DWORD),
        ("dwExtraInfo", ctypes.c_size_t),
    ]


class _HARDWAREINPUT(ctypes.Structure):
    _fields_ = [
        ("uMsg", wintypes.DWORD),
        ("wParamL", wintypes.WORD),
        ("wParamH", wintypes.WORD),
    ]


class _INPUTUNION(ctypes.Union):
    _fields_ = [
        ("ki", _KEYBDINPUT),
        ("mi", _MOUSEINPUT),
        ("hi", _HARDWAREINPUT),
    ]


class _INPUT(ctypes.Structure):
    _fields_ = [("type", wintypes.DWORD), ("u", _INPUTUNION)]


def send_windows_media_key(cmd: int) -> None:
    """Send one key-down + key-up through Win32 SendInput, or raise."""
    if cmd not in VK:
        raise ValueError("Invalid media control")
    if os.name != "nt":
        raise OSError("Remote Spotify media controls require Windows")
    inputs = (_INPUT * 2)()
    for index, flags in enumerate((0, 0x0002)):
        inputs[index].type = 1  # INPUT_KEYBOARD
        inputs[index].u.ki = _KEYBDINPUT(VK[cmd], 0, flags, 0, 0)
    user32 = ctypes.WinDLL("user32", use_last_error=True)
    user32.SendInput.argtypes = (wintypes.UINT, ctypes.POINTER(_INPUT), ctypes.c_int)
    user32.SendInput.restype = wintypes.UINT
    count = user32.SendInput(2, inputs, ctypes.sizeof(_INPUT))
    if count != 2:
        error = ctypes.get_last_error()
        raise OSError(error, "Win32 SendInput did not send both media key events")
