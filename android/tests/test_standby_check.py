import unittest

from standby_check import compare, delivering, serial


def snapshot():
    def reading(n):
        return dict(tv=[14, 255, None, 4, 0], player=[1, 150, n, 2*n, 0], rx=500+2*n, live=True)
    return dict(tv=dict(boot="tv", wake=5, sleep=2, uptime=100),
                player=dict(boot="box", wake=10, sleep=7, uptime=80, session="original"),
                first=reading(20), last=reading(40))


class StandbyTest(unittest.TestCase):
    def test_no_sleep_proof_from_live_alone(self):
        result=compare(snapshot(), snapshot())
        self.assertTrue(result["active_paired_output"])
        self.assertEqual(result["tv"], "no new complete sleep cycle")
        self.assertEqual(result["player"], "no new complete sleep cycle")

    def test_sleep_recorded_independently_for_each_endpoint(self):
        after=snapshot()
        after["tv"].update(sleep=110, wake=125, uptime=200)
        result=compare(snapshot(), after)
        self.assertEqual(result["tv"], "sleep and wake recorded")
        self.assertEqual(result["player"], "no new complete sleep cycle")
        self.assertTrue(result["same_projection_evidence"])
        after["player"].update(sleep=100, wake=112, uptime=120, session=None)
        after["last"]["live"]=False
        result=compare(snapshot(), after)
        self.assertEqual(result["player"], "sleep and wake recorded")
        self.assertFalse(result["same_projection_evidence"])
        self.assertFalse(result["active_paired_output"])

    def test_reboot_and_new_grant_are_not_resume(self):
        after=snapshot()
        after["player"].update(boot="different", sleep=160, wake=175, session="replacement")
        result=compare(snapshot(), after)
        self.assertEqual(result["player"], "rebooted or replaced")
        self.assertFalse(result["same_projection_evidence"])
        self.assertTrue(result["active_paired_output"])

    def test_reject_stale_or_competing_output(self):
        for key, val in (("tv", [14, 255, None, 5, 0]), ("rx", 540), ("live", False),
                         ("player", [1, 150, 20, 60, 0]), ("player", [3, 255, None, 60, 0])):
            data=snapshot()
            data["last"][key]=val
            with self.subTest(key=key, val=val):
                self.assertFalse(delivering(data))

    def test_explicit_private_serial(self):
        self.assertEqual(serial("10.1.2.3:5555"), "10.1.2.3:5555")
        for addr in ("emulator-5582", "192.0.2.1:5555", "10.1.2.3:70000"):
            with self.assertRaises(ValueError):
                serial(addr)
