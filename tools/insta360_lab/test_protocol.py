import unittest

import protocol


class ProtocolTest(unittest.TestCase):
    def test_captured_orbit_vector(self):
        self.assertEqual(
            protocol.orbit_primary_advertisement("X5 1HDKAB"),
            bytes.fromhex(
                "02 01 06 1B FF 4C 00 02 15 09 4F 52 42 49 54 09 "
                "FF 0F 00 31 48 44 4B 41 42 00 00 00 00 E4 01"
            ),
        )

    def test_invalid_serials_are_rejected(self):
        for name in ("X5", "X5 ABC", "X5 ABCDEFG", "X5 AB-CD1", "Camera ABC123"):
            with self.subTest(name=name):
                with self.assertRaises(ValueError):
                    protocol.orbit_manufacturer_data(name)

    def test_supported_model_serials(self):
        for name in ("X6 ABC123", "X4 Air 123456", "GO 3S 654321", "Ace Pro 2 112233"):
            with self.subTest(name=name):
                self.assertEqual(len(protocol.camera_serial(name)), 6)

    def test_gps_states(self):
        self.assertEqual(
            protocol.decode_capture_state(bytes.fromhex("FE EF FE 10 80 06 01 2C 46 01 39 6D")),
            protocol.CaptureState("video", "idle"),
        )
        self.assertEqual(
            protocol.decode_capture_state(bytes.fromhex("FE EF FE 10 80 07 01 2C 46 01 33 35 6D")),
            protocol.CaptureState("video", "idle"),
        )
        self.assertEqual(
            protocol.decode_capture_state(bytes.fromhex("FE EF FE 10 80 09 01 2C 46 01 31 68 30 35 6D")),
            protocol.CaptureState("video", "idle"),
        )
        self.assertIsNone(
            protocol.decode_capture_state(bytes.fromhex("FE EF FE 10 80 07 01 2C 46 01 31 68 30 35 6D"))
        )
        self.assertIsNone(
            protocol.decode_capture_state(bytes.fromhex("FE EF FE 10 80 05 01 2C 46 01 6D"))
        )
        self.assertEqual(
            protocol.decode_capture_state(bytes.fromhex("FE EF FE 10 80 0D 01 0E 46 01 2E 30 30 3A 30 30 3A 30 30")),
            protocol.CaptureState("video", "recording"),
        )
        self.assertEqual(
            protocol.decode_capture_state(bytes.fromhex("FE EF FE 10 80 07 01 1E 46 01 20 34 32")),
            protocol.CaptureState("photo", "idle"),
        )
        self.assertEqual(
            protocol.decode_capture_state(bytes.fromhex("FE EF FE 10 80 09 01 1E 46 01 20 39 39 39 2B")),
            protocol.CaptureState("photo", "idle"),
        )
        self.assertEqual(
            protocol.decode_capture_state(bytes.fromhex("FE EF FE 10 80 05 01 34 2C 02 35")),
            protocol.CaptureState("photo", "starting"),
        )
        self.assertEqual(
            protocol.decode_capture_state(bytes.fromhex("FE EF FE 10 80 06 01 34 2C 02 31 30")),
            protocol.CaptureState("photo", "starting"),
        )

    def test_mini_states(self):
        self.assertTrue(protocol.is_state_candidate(bytes.fromhex("FE EF FE 55 00 07 00 02 00 00 00 00 00")))
        self.assertEqual(
            protocol.decode_capture_state(bytes.fromhex("FE EF FE 55 00 07 00 02 00 00 00 00 00")),
            protocol.CaptureState("video", "recording"),
        )
        self.assertEqual(
            protocol.decode_capture_state(bytes.fromhex("FE EF FE 55 00 07 01 05 00 00 00 00 00")),
            protocol.CaptureState("photo", "saving"),
        )


if __name__ == "__main__":
    unittest.main()
