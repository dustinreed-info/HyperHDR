import unittest
from player_signal import check_script, describe


class PlayerSignalTest(unittest.TestCase):
    def test_youtube(self):
        self.assertEqual(check_script(True).count("google[.]android[.]youtube[.]tv"), 3)
        self.assertNotIn("netflix", check_script(True))
        self.assertNotIn("youtube", check_script())
        report=describe("codec 0 1 0\nforeground 1\nplaying 1\nsharing 1\nzones 0", True)
        self.assertEqual(report[-1], "YouTube has a non-secure video decoder")

    def test_active_only(self):
        data = "codec 1 0 1\nforeground 1\nplaying 1\nsharing 1\nzones 0"
        self.assertIn("secure Dolby Vision", describe(data)[-1])
        for field in ("foreground", "playing"):
            self.assertIn("unconfirmed", describe(data.replace(field+" 1", field+" 0"))[-1])
        for codecs in ("1 1 1", "0 1 1", "0 0 0"):
            self.assertIn("inconclusive", describe(data.replace("1 0 1", codecs))[-1])
        self.assertIn("non-secure", describe(data.replace("1 0 1", "0 1 0"))[-1])
        with self.assertRaises(ValueError):
            describe(data+"\nextra")
