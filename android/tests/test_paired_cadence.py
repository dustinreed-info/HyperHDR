import unittest

from paired_cadence import analyze, private, STAGES, COUNTERS


def sample(seconds, total):
    d = {key: total for key in COUNTERS}
    d.update(bounds=[0, 8, 50, 100], fallback=False, format="RGBW64")
    for stage in STAGES:
        # Old overflow samples must not bias the interval.
        d[stage] = dict(n=500+total, bins=[0, 95*total//100, 0, 4*total//100, 500+total//100])
    return dict(tv=[14, 255, None, 0, 0], player=[1, 150, total, total, 0],
                mono=seconds, age=0, rtt=.005, ddp=d)


class CadenceTest(unittest.TestCase):
    def test_only_new_intervals(self):
        first, last = sample(10, 200), sample(15, 300)
        last["age"] = 1000
        last["player_mono"] = 14
        report = analyze([first, last])
        self.assertEqual(report["per_second"]["present"], 25)
        self.assertEqual(report["per_second"]["sent"], 25)
        self.assertEqual(report["callback"], dict(intervals=100, p95_upper_ms=8, p99_upper_ms=100, over50=5))

    def test_no_silent_reset(self):
        rows = [sample(1, 200), sample(2, 100), sample(3, 300)]
        with self.assertRaises(ValueError):
            analyze(rows)

    def test_no_mixed_routes(self):
        for key, value in (("tv", [14, 255, None, 10, 0]), ("tv", [7, 255, None, 0, 0]),
                           ("player", [3, 255, None, 0, 0])):
            with self.subTest(key=key, value=value), self.assertRaises(ValueError):
                analyze([sample(1, 200), dict(sample(2, 300), **{key: value})])

    def test_invalid_histogram(self):
        last = sample(1, 300)
        last["ddp"]["locked"]["bins"][1] += 1
        with self.assertRaises(ValueError):
            analyze([sample(0, 200), last])

    def test_private_addresses_only(self):
        self.assertEqual(private("172.20.0.1"), "172.20.0.1")
        for addr in ("127.0.0.1", "192.0.2.1", "192.168.1.1:80", "169.254.1.1"):
            with self.assertRaises(ValueError):
                private(addr)
