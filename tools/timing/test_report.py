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
            writer.writerow(report.CONTEXT + report.FIELDS)
            for i, us in enumerate(values):
                writer.writerow([int(i>=10), i, 111, 32, 2*i, us*1000, us*500, 0, 0, 0, 0, 0, us*500])

    def test_percentiles(self):
        self.write(range(1,21))
        data = report.analyze(self.path, 2)
        self.assertEqual(data["overall"]["timings"]["total"], dict(mean_us=10.5,p95_us=19,total_ms=.21))
        self.assertEqual([g["ticks"] for g in data["games"]], [10,10])
        self.assertEqual(data["overall"]["slowest_ns"][0]["monsters"], 38)
        self.assertEqual(data["overall"]["timings"]["pathfinding"]["mean_us"], 5.25)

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

    def test_overcount(self):
        self.write([1])
        self.path.write_text(self.path.read_text().replace(",1000,",",999,"))
        with self.assertRaises(ValueError):
            report.analyze(self.path)


if __name__ == "__main__":
    unittest.main()
