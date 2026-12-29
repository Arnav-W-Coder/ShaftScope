import sqlite3
import subprocess
import unittest
from monitor import Detector, ROOT, consume, decode, initialize, snapshot


class MonitorTests(unittest.TestCase):
    def test_transient_does_not_trip(self):
        d = Detector([[.1]*3]*7)
        self.assertEqual(d.update([.2, .1, .1])[0], "Watch")
        self.assertEqual(d.update([.1]*3)[0], "Stable")

    def test_band_persistence_and_recovery(self):
        d = Detector([[.1]*3]*6+[[40]*3])
        for i in range(3):
            d.update([.1, .2, .1])
        self.assertEqual(d.update([.1, .14, .1]), ("Alert", "Shaft"))
        for i in range(2):
            self.assertEqual(d.update([.1]*3)[0], "Alert")
        self.assertEqual(d.update([.1]*3)[0], "Stable")

    def test_bad_stream(self):
        for line in ["2048,1", "2048,nan"+",0"*203, "3072"+",0"*204]:
            with self.assertRaises(ValueError):
                decode(line, 2048)

    def test_full_cycle(self):
        db = sqlite3.connect(":memory:")
        self.addCleanup(db.close)
        initialize(db)
        lines = subprocess.check_output([ROOT/"shaftscope", "stream", "fixture", "1800"],
                                        text=True).splitlines()
        shared = {}
        consume(db, "demo", 1800, lines, shared)
        report = snapshot(db, 0, shared)
        self.assertEqual(len(report["spectrum"]), 200)
        self.assertEqual(len(report["rows"]), 27)
        transitions = []
        for row in report["rows"]:
            if not transitions or transitions[-1][0] != row["state"]:
                transitions.append((row["state"], row["n"]/800))
        self.assertEqual([s for s, t in transitions],
                         ["Learning", "Stable", "Watch", "Alert", "Stable"])
        self.assertTrue(14 < transitions[3][1] < 18)
        self.assertTrue(26 < transitions[4][1] < 31)
        db.rollback()
        db.execute("UPDATE frames SET stamp=0")
        db.commit()
        consume(db, "demo", 1800, lines[:1], shared)
        self.assertEqual(len(snapshot(db, 0, shared)["runs"]), 1)


if __name__ == "__main__":
    unittest.main()
