import json
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
from floor_layout import exclude_onn_badge, layout


class LampTest(unittest.TestCase):
    def setUp(self):
        self.leds = [dict(hmin=0, hmax=1, vmin=.92, vmax=1, group=0) for _ in range(94)]
        for lo, hi, n in ((.95, 1, 25), (0, .05, 27)):
            self.leds.extend(dict(hmin=lo, hmax=hi, vmin=1-(i+1)/n, vmax=1-i/n,
                                  name=str(i), group=0) for i in range(n))

    def test_floor_and_edges(self):
        result = layout(self.leds)
        self.assertEqual(result, layout(result))
        self.assertEqual(result[:58], self.leds[:58])
        self.assertEqual(len(set(z['hmin'] for z in result[58:94])), 36)
        for i in range(58, 94):
            self.assertAlmostEqual(result[i]['hmin'], (i-58)/36, places=5)
            self.assertAlmostEqual(result[i]['hmax'], (i-57)/36, places=5)
        for first, below, count in ((94, 12, 25), (119, 13, 27)):
            lamp = result[first:first+count]
            self.assertEqual(len({z['vmin'] for z in lamp}), count-below)
            self.assertTrue(all(z['vmax'] == 1 for z in lamp[:below+1]))
            self.assertEqual(lamp[-1]['vmin'], 0)
            for i in range(below+1, count):
                self.assertEqual(lamp[i-1]['vmin'], lamp[i]['vmax'])
                self.assertEqual(lamp[i]['name'], str(i))

    def test_reject_wrong_room_or_direction(self):
        for args in ((self.leds[:140],), (self.leds, 25), (self.leds, -1)):
            with self.assertRaises(ValueError):
                layout(*args)
        self.leds[119:] = reversed(self.leds[119:])
        with self.assertRaises(ValueError):
            layout(self.leds)


class OnnBadgeTest(unittest.TestCase):
    def setUp(self):
        self.zones = json.loads(Path(__file__).with_name('ws2805-layout.json').read_text())

    def test_badge_geometry(self):
        before = json.dumps(self.zones)
        fixed = exclude_onn_badge(self.zones)
        self.assertEqual(json.dumps(self.zones), before)
        self.assertEqual(exclude_onn_badge(layout(fixed)), fixed)
        self.assertEqual([i for i, z in enumerate(fixed) if z != self.zones[i]], [41, 42, 43, 118])
        for z in fixed:
            x, r = (round(z[k]*640) for k in ('hmin', 'hmax'))
            y, b = (round(z[k]*360) for k in ('vmin', 'vmax'))
            self.assertTrue(0 <= x < r <= 640 and 0 <= y < b <= 360)
            self.assertTrue(r <= 613 or x >= 632 or b <= 8 or y >= 20)

    def test_reject_wrong_layout(self):
        with self.assertRaises(ValueError):
            exclude_onn_badge(self.zones[:-1])
        with self.assertRaises(ValueError):
            exclude_onn_badge(layout(self.zones, right_below=10))
        self.zones[40] = self.zones[41]
        with self.assertRaises(ValueError):
            exclude_onn_badge(self.zones)
