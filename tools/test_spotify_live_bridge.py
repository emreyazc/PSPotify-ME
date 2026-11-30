"""Pure-Python packet contract checks; no audio hardware required."""
import unittest
import spotify_live_bridge as bridge


class SpotifyLivePacketTest(unittest.TestCase):
    def setUp(self):
        self.key = bytes.fromhex("0123456789abcdef")

    def test_valid_packet(self):
        body = bytes(256 * 4)
        packet = bridge.make_packet(self.key, 17, 256, body)
        self.assertEqual(len(packet), 1044)
        magic, key, sequence, frames, flags = bridge.HEADER.unpack(packet[:20])
        self.assertEqual((magic, key, sequence, frames, flags),
                         (b"PSA1", self.key, 17, 256, 0))
        self.assertEqual(packet[20:], body)

    def test_partial_last_chunk(self):
        packet = bridge.make_packet(self.key, 8, 1, b"\\x01\\x02\\x03\\x04")
        self.assertEqual(len(packet), 24)

    def test_sequence_wrap(self):
        packet = bridge.make_packet(self.key, 2**32 + 5, 256, bytes(1024))
        self.assertEqual(bridge.HEADER.unpack(packet[:20])[2], 5)

    def test_reject_bad_frame_size(self):
        for frames in (0, 257):
            with self.assertRaises(ValueError):
                bridge.make_packet(self.key, 0, frames, bytes(frames * 4))

    def test_reject_wrong_key(self):
        with self.assertRaises(ValueError):
            bridge.make_packet(b"short", 0, 256, bytes(1024))

    def test_reject_wrong_pcm_size(self):
        with self.assertRaises(ValueError):
            bridge.make_packet(self.key, 0, 256, bytes(512))


if __name__ == "__main__":
    unittest.main()
