#!/usr/bin/env python3
"""Reference chart tests with rotated wiring and independent preview replies."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'resources/scripts'))
from afterglow import summarize, compare, REFERENCE


def run_chart(shift=0, crop=0, output=True, mirror=True, frames=22):
    boxes = [[i*64, y, 64, 26, 1, 0] for y in (0, 190) for i in range(6)]
    colors = [[240, g, 0] for g in (0, 45+shift, 125, 162, 205, 240)]
    colors += colors[::-1] if mirror else colors[:]
    rgb = sum(colors[3:]+colors[:3], [])
    for i in range(frames):
        row = [i/10, 'sampling', rgb, None, [0, 0, 0, crop]]
        if not i:
            row.append(boxes[3:]+boxes[:3])
        yield row
        if output:
            yield [i/10+.04, 'rgbw', rgb, [0]*12, None]


class TestAfterglow(unittest.TestCase):
    def test_matching(self):
        before = summarize(run_chart())
        after = summarize(run_chart(shift=12))
        compare(before, after)
        self.assertEqual(after['frames'], 17)
        self.assertEqual(after['patches']['vermilion']['change']['mapped'], [0, 12, 0])
        self.assertEqual(after['patches']['red']['change']['ice'], [0]*4)
        self.assertEqual(after['patches']['yellow']['greenRatioError'], 0)
        self.assertEqual(after['patches']['gold']['reference'], [255, REFERENCE[4], 0])

    def test_reject(self):
        for kwargs in (dict(frames=9), dict(output=False), dict(mirror=False), dict(crop=15)):
            with self.subTest(kwargs=kwargs), self.assertRaises(ValueError):
                summarize(run_chart(**kwargs))

    def test_best_paired_window(self):
        rows = list(run_chart(shift=20)) + list(run_chart(output=False, frames=30))
        self.assertEqual(summarize(rows)['patches']['vermilion']['mapped'], [240, 65, 0])
        with self.assertRaises(ValueError):
            summarize([r for r in run_chart() if r[1] == 'sampling' or r[0] < .5])


if __name__ == '__main__':
    unittest.main()
