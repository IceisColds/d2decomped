# SPDX-License-Identifier: GPL-3.0-or-later
import csv
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

import report


class Timing(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name)/"ticks.csv"

    def write(self, values):
        with self.path.open("w", newline="") as output:
            writer = csv.writer(output)
            writer.writerow(report.CONTEXT + report.LEGACY)
            for i, us in enumerate(values):
                writer.writerow([int(i>=10), i, 111, 32, 2*i, us*1000, us*500, 0, 0, 0, 0, 0, us*500])

    def test_percentiles(self):
        self.write(range(1,21))
        data = report.analyze(self.path, 2)
        self.assertEqual(data["overall"]["timings"]["total"], dict(mean_us=10.5,p95_us=19,total_ms=.21,share_pct=100))
        self.assertEqual([g["ticks"] for g in data["games"]], [10,10])
        self.assertEqual(data["overall"]["slowest_ns"][0]["monsters"], 38)
        self.assertEqual(data["overall"]["timings"]["pathfinding"]["mean_us"], 5.25)

    def test_expanded_and_mixed(self):
        self.write([10])
        old = report.analyze(self.path)
        with self.path.open("w", newline="") as output:
            writer = csv.writer(output)
            writer.writerow(report.CONTEXT + report.FIELDS)
            writer.writerow([0, 0, 111, 35, 400, 10000, 5000, 0, 0, 0, 0, 0, 1500, 1000, 1000, 500, 500, 500])
        new = report.analyze(self.path)
        stats = new["overall"]["timings"]
        self.assertEqual(stats["world_tick"]["share_pct"], 15)
        self.assertEqual(sum(v["share_pct"] for k, v in stats.items() if k != "total"), 100)
        self.assertNotIn("other", report.comparison(old, new))
        self.assertIn("brain", report.comparison(new, new))

    def test_compare(self):
        self.write([8,8])
        before = report.analyze(self.path)
        self.write([2,6])
        after = report.analyze(self.path)
        changes = report.comparison(before,after)
        self.assertEqual(changes["total"]["mean_percent"], -50)
        self.assertIsNone(changes["loot"]["mean_percent"])
        before["header"] = {"seed":1}
        with self.assertRaises(ValueError):
            report.comparison(before,after)

    def test_live_lab_even_at_row_boundary(self):
        self.write([1, 2])
        (self.path.parent/"reproduce.json").write_text("[]")
        with self.assertRaisesRegex(ValueError, "Incomplete tick file"):
            report.analyze(self.path)

    def test_partial_tail(self):
        self.write([1, 2])
        data = self.path.read_bytes()
        for bad in (b"", data[:-3], data + b"0,2,111,", data + b"0,2,111,\n"):
            self.path.write_bytes(bad)
            with self.assertRaisesRegex(ValueError, "Incomplete tick file"):
                report.analyze(self.path)

    def test_unfinished_events(self):
        self.write([1])
        events = self.path.parent/"events.jsonl"
        events.write_text('{"tick":0}\n')
        with self.assertRaisesRegex(ValueError, "Incomplete tick file"):
            report.analyze(self.path)
        events.write_text('{"end_tick":0}\n')
        self.assertEqual(report.analyze(self.path)["overall"]["ticks"], 1)

    def test_overcount(self):
        self.write([1])
        self.path.write_text(self.path.read_text().replace(",1000,",",999,"))
        with self.assertRaisesRegex(ValueError, "Invalid accounting"):
            report.analyze(self.path)


if __name__ == "__main__":
    unittest.main()
