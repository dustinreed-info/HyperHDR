#!/usr/bin/env python3
"""Exercise the optional LUT builder independently of any TV profile."""
from pathlib import Path
from tempfile import TemporaryDirectory
import sys
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'resources/scripts'))
from hdr_orange import adjust_orange, build, calibration, recover_vermilion, SECTION_BYTES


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

    def test_calibrated_recovery(self):
        # Synthetic NV12 codes with a saturated red and clipped vermilion.
        data = [[80, 99, 219], [80, 90, 219], [117, 68, 191],
                [140, 54, 173], [158, 38, 154], [181, 27, 137]]
        rgb = [[237, 0, 4], [237, 0, 0], [235, 127, 0],
               [230, 152, 0], [228, 199, 0], [224, 244, 0]]
        names = ('red', 'vermilion', 'orange', 'amber', 'gold', 'yellow')
        report = dict(yuv=data, patches={k: dict(mapped=v) for k, v in zip(names, rgb)})
        with TemporaryDirectory() as folder:
            src = Path(folder) / 'test.3d'
            with src.open('wb') as f:
                f.truncate(3 * SECTION_BYTES)
                for (y, u, v), patch in zip(data, rgb):
                    f.seek(SECTION_BYTES + ((v*256+u)*256+y)*3)
                    f.write(bytes(patch))
            profile = calibration(report, src, 0)
            block = np.zeros((1, 256, 256, 3), dtype=np.uint8)
            block[0, :, :] = [237, 0, 0]
            block[0, 90, 83] = [237, 5, 70]
            block[0, 90, 84] = [237, 110, 0]
            block[0, 90, 85] = [255, 255, 255]
            original = block.copy()
            recover_vermilion(block, 219, profile)
            self.assertEqual(block[0, 90, 80].tolist(), [237, 59, 0])
            np.testing.assert_array_equal(block[0, 90, 83:86], original[0, 90, 83:86])
            np.testing.assert_array_equal(block[0, 99:], original[0, 99:])
            np.testing.assert_array_equal(block[0, :, :40], original[0, :, :40])
            np.testing.assert_array_equal(block[..., [0, 2]], original[..., [0, 2]])
            self.assertTrue(np.all(np.diff(block[0, 90:100, 80, 1].astype(int)) <= 0))
            with self.assertRaises(ValueError):
                calibration(dict(report, yuv=[data[0]] + data[:5]), src, 0)
            report['patches']['yellow']['mapped'] = [0, 0, 0]
            with self.assertRaises(ValueError):
                calibration(report, src, 0)
            with self.assertRaises(ValueError):
                calibration({}, src, 0)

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
