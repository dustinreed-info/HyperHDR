import csv
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from paired_hold import analyze, HEADER


class HoldTest(unittest.TestCase):
    def test_ordinary_recovery_and_open_end(self):
        trace = analyze(Path(__file__).with_name("paired-idle-dev11.csv"))
        self.assertEqual(trace["samples"], 155)
        self.assertEqual([i["recovered"] for i in trace["interruptions"]], [16.572, 27.714, None])
        self.assertEqual([i["stale"] for i in trace["interruptions"]], [False, True, True])

    def test_steady_paired_menu(self):
        with TemporaryDirectory() as folder:
            path = Path(folder)/"hold.csv"
            with path.open("w") as out:
                csv.writer(out).writerows([HEADER, [1, 14, 255, 3, 1, 150, 1, 1, 0],
                                           [2, 14, 255, 3, 1, 150, 2, 2, 0]])
            self.assertEqual(analyze(path), dict(seconds=1, samples=2, max_poll_gap=1,
                                                 tx=1, errors=0, interruptions=[]))

    def test_counter_resets_and_input_changes(self):
        with TemporaryDirectory() as folder:
            path = Path(folder)/"hold.csv"
            for index, bad in enumerate([1, 7, 150, 4, 19, 120, 0, 0, -1]):
                last = [2, 14, 255, 3, 1, 150, 2, 2, 0]
                last[index] = bad
                with path.open("w") as out:
                    csv.writer(out).writerows([HEADER, [1, 14, 255, 3, 1, 150, 1, 1, 0], last])
                with self.assertRaises(ValueError):
                    analyze(path)
