import unittest
from paired_transition import evaluate, load


class TransitionTest(unittest.TestCase):
    def test_observed_power_cycle_without_reboot(self):
        result = evaluate(load("standby"), "standby")
        self.assertEqual(result["settled_idle_polls"], 10)
        self.assertEqual(result["first_live_poll_after_command_s"], 4.085)
        self.assertEqual((result["followup_tx"], result["followup_rx"]), (28, 27))

    def test_observed_dashboard_return(self):
        result = evaluate(load("return"), "return")
        self.assertEqual(result["settled_idle_polls"], 8)
        self.assertEqual(result["first_live_poll_after_command_s"], 2.612)
        self.assertEqual((result["followup_tx"], result["followup_rx"]), (39, 39))

    def test_return_is_not_sleep(self):
        with self.assertRaises(ValueError):
            evaluate(load("return"), "standby")

    def test_bad_sample_cannot_be_skipped(self):
        for index, field, value in ((0, 0, float("nan")), (2, 0, .7), (0, 3, None),
                                    (6, 2, "Awake"), (5, 6, 5), (13, 0, 9.9)):
            rows = load("standby")
            rows[index][field] = value
            with self.subTest(index=index, field=field), self.assertRaises(ValueError):
                evaluate(rows, "standby")

    def test_wrong_owner_pause_traffic_and_lost_grant(self):
        for index, device, field, val in ((0, 3, 3, 1), (7, 4, 3, 4710), (10, 5, 3, 672),
                                          (-1, 4, 0, 19), (-2, 4, 4, 2), (-1, 5, 2, False),
                                          (-1, 5, 3, 0), (-1, 4, 3, 1)):
            rows = load("standby")
            rows[index][device][field] = val
            with self.subTest(index=index, device=device, field=field), self.assertRaises(ValueError):
                evaluate(rows, "standby")

    def test_latched_status_is_not_fresh_delivery(self):
        rows = load("standby")
        for row in rows[21:]:
            row[5][3] = rows[21][5][3]
        with self.assertRaises(ValueError):
            evaluate(rows, "standby")

    def test_insufficient_evidence(self):
        rows = load("return")
        for sample in (rows[4:], rows[:32], rows[:4] + rows[18:], rows[:12]):
            with self.assertRaises(ValueError):
                evaluate(sample, "return")
