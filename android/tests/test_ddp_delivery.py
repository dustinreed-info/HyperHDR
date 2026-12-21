from pathlib import Path
import json
import unittest

from ddp_delivery import delivery
from test_paired_cadence import sample


def frames(sent):
    """Simulate a slow HTTP status read after each player poll."""
    rows = []
    for i, count in enumerate(sent):
        r = sample(i*5+1, i*400+100)
        r.update(player_mono=i*5+.1, rtt=1.6)
        r["player"][3] = count
        r["ddp"]["entryMiss"] = 0
        rows.append(r)
    return rows


class DeliveryTest(unittest.TestCase):
    def test_real_busy_and_quiet_polling(self):
        for name, delta in (("delivery", 816), ("quiet", 0)):
            path = Path(__file__).with_name("paired-"+name+"-dev11.jsonl")
            result = delivery([json.loads(s) for s in path.read_text().splitlines()], 146)
            self.assertEqual(result["datagram_bytes"], 1178)
            self.assertEqual(len(result["windows"]), 1)
            self.assertEqual(result["windows"][0]["unmatched_in_window"], delta)

    def test_do_not_charge_boundary_mismatch_to_network(self):
        # 1800 submissions vs 1200 callback intervals, only 600 strictly inside.
        result = delivery(frames([0, 600, 1200, 1800]), 180)
        self.assertEqual(result["windows"][0]["inner_sent"], 600)
        self.assertEqual(result["windows"][0]["unmatched_in_window"], 0)

    def test_split_around_still_picture(self):
        result = delivery(frames([0, 600, 1200, 1800, 1805, 2405, 3005, 3605]), 146)
        self.assertEqual([(w["first_index"], w["last_index"]) for w in result["windows"]],
                         [(0, 3), (4, 7)])
        self.assertEqual(delivery(frames([0, 2, 4, 5]), 146)["windows"], [])

    def test_exclude_observer_contention(self):
        rows = frames([0, 600, 1200, 1800, 2400, 3000, 3600, 4200])
        rows[-1]["ddp"]["entryMiss"] = 6
        self.assertEqual(delivery(rows, 146)["windows"][0]["unmatched_in_window"], 194)

    def test_reject_mixed_or_unsynchronized_data(self):
        for change in (dict(player_mono=None), dict(age=5001), dict(rtt=-1),
                       dict(player_mono=.1), dict(mono=float("nan"))):
            rows = frames([0, 600, 1200, 1800])
            rows[1].update(change)
            with self.assertRaises(ValueError):
                delivery(rows, 146)

    def test_require_single_packet_and_successful_sends(self):
        rows = frames([0, 600, 1200, 1800])
        for leds in (0, 181, 1.2):
            with self.assertRaises(ValueError):
                delivery(rows, leds)
        rows[-1]["player"][4] = 1
        with self.assertRaises(ValueError):
            delivery(rows, 146)
