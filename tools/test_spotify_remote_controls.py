"""BG-18: control protocol tests; works without Windows or PSP hardware."""
import struct
import unittest

from spotify_remote_controls import (
    CMD_NEXT, CMD_PLAY_PAUSE, CMD_PREV, CONTROL_HEADER, CONTROL_MAGIC,
    HEARTBEAT_MAGIC, parse_control,
)


class RemoteControlProtocolTests(unittest.TestCase):
    key = bytes.fromhex("0123456789abcdef")
    ip = "192.168.1.6"

    def packet(self, seq=42, cmd=CMD_NEXT, key=None, magic=CONTROL_MAGIC, flags=0):
        return CONTROL_HEADER.pack(
            magic, key if key is not None else self.key, seq, cmd, flags
        )

    def test_packet_length_and_command_ids(self):
        self.assertEqual(CONTROL_HEADER.size, 20)
        for cmd in (CMD_PLAY_PAUSE, CMD_NEXT, CMD_PREV):
            self.assertEqual(
                parse_control(self.packet(cmd=cmd), self.key, self.ip, self.ip, None),
                (42, cmd),
            )

    def test_reject_wrong_key_and_source(self):
        self.assertIsNone(parse_control(
            self.packet(key=b"12345678"), self.key, self.ip, self.ip, None
        ))
        self.assertIsNone(parse_control(
            self.packet(), self.key, "192.168.1.77", self.ip, None
        ))

    def test_reject_corrupt_and_unknown_commands(self):
        for pkt in (
            b"", self.packet() + b"x", self.packet(magic=b"BAD!"),
            self.packet(flags=1), self.packet(cmd=0), self.packet(cmd=4),
        ):
            self.assertIsNone(parse_control(pkt, self.key, self.ip, self.ip, None))

    def test_reject_retransmitted_sequence(self):
        self.assertIsNone(parse_control(
            self.packet(seq=10), self.key, self.ip, self.ip, 10
        ))
        self.assertIsNone(parse_control(
            self.packet(seq=9), self.key, self.ip, self.ip, 10
        ))
        self.assertEqual(parse_control(
            self.packet(seq=11), self.key, self.ip, self.ip, 10
        ), (11, CMD_NEXT))

    def test_heartbeat_is_not_media_command(self):
        # Heartbeat stays a separate 12-byte data-plane packet.
        heartbeat = HEARTBEAT_MAGIC + self.key
        self.assertEqual(len(heartbeat), 12)
        self.assertIsNone(parse_control(
            heartbeat, self.key, self.ip, self.ip, None
        ))

    def test_windows_media_keyboard_structure(self):
        # Host unit test on Windows catches SendInput ABI packing errors.
        import ctypes
        import os
        from spotify_remote_controls import _INPUT
        if os.name == "nt":
            expected = 40 if ctypes.sizeof(ctypes.c_void_p) == 8 else 28
            self.assertEqual(ctypes.sizeof(_INPUT), expected)

    def test_sequence_wrap(self):
        self.assertEqual(parse_control(
            self.packet(seq=0), self.key, self.ip, self.ip, 0xffffffff
        ), (0, CMD_NEXT))
        self.assertIsNone(parse_control(
            self.packet(seq=0xffffffff), self.key, self.ip, self.ip, 0
        ))


if __name__ == "__main__":
    unittest.main()
