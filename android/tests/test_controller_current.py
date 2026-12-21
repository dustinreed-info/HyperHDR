import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from controller_current import HEADER, summarize, counters


class ControllerCurrentTest(unittest.TestCase):
    def test_field_reports(self):
        for version, maximum, packets in ((11, 1730, 6163), (16, 1043, 1923)):
            totals = summarize(Path(__file__).with_name(f"paired-current-dev{version}.csv"))
            self.assertEqual(totals["max_estimated_mA"], maximum)
            self.assertEqual(totals["packets"], packets)
            self.assertEqual(totals["at_budget_samples"], 0)

    def test_estimate_is_valid_only_during_live_player_output(self):
        state = dict(on=True, bri=230)
        info = dict(live=True, lm="DDP", lip="player", leds=dict(pwr=900, maxpwr=5000),
                    ddp=dict(format="RGBW64", fallback=False, rx=25, lockMiss=2))
        s = dict(state=state, info=info)
        self.assertEqual(counters(s, "player"), (900, 5000, 25, 2, 230))
        for obj, key, new in ((state, "on", False), (info, "live", False), (info, "lip", "other"),
                              (info["ddp"], "fallback", True), (info["ddp"], "format", "RGB24")):
            old = obj[key]
            obj[key] = new
            with self.assertRaises(ValueError):
                counters(s, "player")
            obj[key] = old

    def test_invalid_or_stale_data(self):
        with TemporaryDirectory() as root:
            path = Path(root) / "readings.csv"
            for last in ("nan,120,5000,34,2,100", "2,120,5000,30,2,100", "2,100,5000,12,1,100",
                         "2,120,0,31,2,100", "2,200,5000,40,2,200", "0,1", "2,0,5000,42,2,100"):
                path.write_text(",".join(HEADER) + "\n0,123,5000,30,2,100\n" + last + "\n")
                with self.subTest(last=last), self.assertRaises(ValueError):
                    summarize(path)

    def test_limit_report_is_a_sample_count(self):
        with TemporaryDirectory() as root:
            path = Path(root) / "readings.csv"
            path.write_text(",".join(HEADER) + "\n0,123,5000,30,2,100\n2,5000,5000,31,2,100\n")
            self.assertEqual(summarize(path)["at_budget_samples"], 1)
