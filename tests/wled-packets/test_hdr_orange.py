#!/usr/bin/env python3
"""Exercise the optional LUT builder independently of any TV profile."""
from pathlib import Path
from tempfile import TemporaryDirectory
import sys
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'resources/scripts'))
from hdr_orange import adjust_orange, build


class TestOrange(unittest.TestCase):
    def test_hues(self):
        rgb = np.array([[250, 52, 0], [196, 15, 7], [255, 0, 0], [215, 147, 115],
                        [255, 255, 0], [0, 255, 0], [0, 0, 255], [0, 0, 0], [255, 255, 255]], dtype=np.uint8)
        original = rgb.copy()
        adjust_orange(rgb, .21)
        np.testing.assert_array_equal(rgb[1:], original[1:])
        np.testing.assert_array_equal(rgb[0], [250, 100, 0])

    def test_ramps(self):
        for r in (0, 1, 12, 128, 244, 255):
            for b in (0, 1, 36, 159, 255):
                rgb = np.array([[r, g, b] for g in range(256)], dtype=np.uint8)
                original = rgb.copy()
                adjust_orange(rgb, 0)
                np.testing.assert_array_equal(rgb, original)
                adjust_orange(rgb, .26)
                self.assertTrue(np.all(np.diff(rgb[:, 1].astype(int)) >= 0))
                self.assertTrue(np.all(rgb[:, 1] >= original[:, 1]))
                np.testing.assert_array_equal(rgb[:, [0, 2]], original[:, [0, 2]])

    def test_invalid_inputs(self):
        with TemporaryDirectory() as folder:
            src, dst = Path(folder) / 'a', Path(folder) / 'b'
            src.write_bytes(b'wrong size')
            with self.assertRaises(ValueError):
                build(src, dst, .21)
            self.assertFalse(dst.exists())
        for strength in (-1, float('nan'), .27):
            with self.assertRaises(ValueError):
                adjust_orange(np.zeros((1, 3), dtype=np.uint8), strength)


if __name__ == '__main__':
    unittest.main()
