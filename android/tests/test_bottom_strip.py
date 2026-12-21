import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from bottom_strip import remap


class BottomStripTest(unittest.TestCase):
    def setUp(self):
        self.zones = [dict(hmin=0, hmax=1, vmin=.92, vmax=1, group=0, name=str(i)) for i in range(146)]

    def test_centered_36_groups(self):
        result = remap(self.zones, 58, 36, 1675, 50)
        self.assertEqual(result[:58] + result[94:], self.zones[:58] + self.zones[94:])
        strip = result[58:94]
        self.assertEqual(len(set(z['hmin'] for z in strip)), 34)
        self.assertEqual(strip[0]['hmin'], 0)
        self.assertEqual(strip[-1]['hmax'], 1)
        for i, z in enumerate(strip):
            self.assertEqual(z['name'], str(58+i))
            self.assertLess(z['hmin'], z['hmax'])
            self.assertAlmostEqual(z['hmax'], 1-strip[-1-i]['hmin'])
            if 1 < i < 35:
                self.assertEqual(strip[i-1]['hmax'], z['hmin'])
        self.assertEqual(strip[1]['hmax'], round(37.5/1675, 6))

    def test_shorter_and_shifted(self):
        result = remap(self.zones, 0, 4, 500, 100, 25)
        self.assertEqual((result[0]['hmin'], result[3]['hmax']), (.15, .95))
        self.assertEqual(self.zones[0]['hmin'], 0)

    def test_refuse_bad_ranges_and_other_edges(self):
        for parameters in [(-1, 2, 500, 100), (0, 147, 500, 100), (0, 2, 500, 0),
                           (0, 2, 500, float('nan')), (0, 2, 500, 100, 1000)]:
            with self.assertRaises(ValueError):
                remap(self.zones, *parameters)
        self.zones[58]['vmin'] = 0
        with self.assertRaises(ValueError):
            remap(self.zones, 58, 36, 1675, 50)


if __name__ == '__main__':
    unittest.main()
