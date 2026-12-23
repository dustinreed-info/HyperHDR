import unittest
from ddp_window import report


def sample(t, pending=False, legacy=False, **changes):
    empty = [0]*4
    d = dict(ready=int(pending), shown=0, coalesced=0, cleared=0, pending=pending, ageBins=empty)
    if not legacy:
        d.update(rapidReplacements=0, heldRepeats=0, pushAfterHold=0)
    d.update(changes)
    stats = dict(n=0, bins=empty)
    data = dict(bounds=[2,16,50], format='RGBW64', fallback=False, callback=stats,
                locked=stats, present=stats, delivery=d)
    return (t, dict(live=True, lm='DDP', uptime=t, cacheAge=0, ddp=data))


class Delivery(unittest.TestCase):
    def test_burst(self):
        row = report(sample(0), sample(2, ready=5, coalesced=3, rapidReplacements=3,
                                       shown=2, ageBins=[0,2,0,0]))
        self.assertEqual(row['delivery']['freshPerSecond'], 1)
        self.assertIn('2 ms', row['observations'][0])

    def test_legacy(self):
        self.assertNotIn('rapidReplacements', report(sample(0, legacy=True),
                         sample(1, legacy=True))['delivery'])

    def test_interval_boundary(self):
        result = report(sample(1, True), sample(2, True, ready=2, coalesced=1, pushAfterHold=1))
        self.assertEqual(result['delivery']['replacedPctOfCandidates'], 50)

    def test_reject_inconsistent_window(self):
        for bad in [sample(1, rapidReplacements=1), sample(1, pushAfterHold=2),
                    sample(1, heldRepeats=True), sample(1, legacy=True)]:
            with self.assertRaises(ValueError):
                report(sample(0), bad)
