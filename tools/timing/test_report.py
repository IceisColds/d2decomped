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

    def split(self, rows):
        with self.path.open("w", newline="") as output:
            writer = csv.DictWriter(output, fieldnames=report.POPULATION + report.SPLIT, restval=0)
            writer.writeheader()
            for i, (area, living, dead, timings) in enumerate(rows):
                writer.writerow(dict(game=0, tick=i, area=area, level=35, living=living, dead=dead,
                                     monsters=living+dead, total=sum(timings.values()), **timings))

    def test_lay_diagnostics(self):
        self.split([(111, 2, 3, dict(room_sweep=8000))])
        before = report.analyze(self.path)
        with self.path.open("w", newline="") as output:
            writer = csv.DictWriter(output, fieldnames=report.POPULATION + report.SPLIT + report.LAY_COLUMNS, restval=0)
            writer.writeheader()
            writer.writerow(dict(total=8000, room_sweep=8000, camp_rooms_ns=6000, sweep_camp_rooms_ns=6000,
                                 lay_probe_ns=12000, relevel_direct=3, sweep_relevel_direct=2, ring_creations=1))
        after = report.analyze(self.path)
        self.assertEqual(after["overall"]["timings"], before["overall"]["timings"])
        self.assertEqual(after["overall"]["slowest_ns"][0]["sweep_relevel_direct"], 2)
        self.assertEqual(report.comparison(before, after)["room_sweep"]["mean_us"], 0)
        self.path.write_text(self.path.read_text().replace("sweep_lay_probe_ns", "wrong_column"))
        with self.assertRaisesRegex(ValueError, "Unexpected tick CSV header"):
            report.analyze(self.path)

    def test_hotspots_and_population(self):
        self.split([
            (111, 51, 0, dict(monster_ai=9000, restamp=1000, crowd_track=2500, world_tick=500)),
            (111, 53, 2, dict(restamp=2000, crowd_track=2500, states=500)),
            (111, 52, 25, dict(restamp=3000)),
            (112, 52, 25, dict(restamp=500)),
        ])
        data = report.analyze(self.path, band=25)["overall"]
        self.assertEqual([h["name"] for h in data["hotspots"]], ["restamp", "crowd_track"])
        self.assertEqual(data["world_mean_us"], 3.125)
        self.assertAlmostEqual(data["hotspots"][0]["world_pct"], 52)
        self.assertEqual(data["slowest_ns"][0]["living"], 51)
        self.assertEqual([g["ticks"] for g in data["population"]], [2, 1, 1])
        self.assertEqual(data["population"][0]["mean_us"]["restamp"], 1.5)
        self.assertEqual(data["population"][1]["dead_min"], 25)

    def test_no_named_time(self):
        self.split([(111, 0, 0, dict(level_load=500))])
        data = report.analyze(self.path)["overall"]
        self.assertEqual(data["hotspots"], [])
        self.assertEqual(data["world_mean_us"], 0)
        self.assertNotIn("population", data)

    def test_counts_must_balance(self):
        self.split([(111, 349, 51, dict(crowd=10))])
        self.path.write_text(self.path.read_text().replace(",400,", ",401,"))
        with self.assertRaisesRegex(ValueError, "monster counts"):
            report.analyze(self.path)

    def test_compare_split_with_previous(self):
        with self.path.open("w", newline="") as output:
            writer = csv.writer(output)
            writer.writerow(report.CONTEXT + report.FIELDS)
            writer.writerow([0, 0, 111, 35, 400, 10000, 5000, 0, 0, 0, 0, 0, 1500, 1000, 1000, 500, 500, 500])
        old = report.analyze(self.path)
        self.split([(111, 349, 51, dict(crowd=10, world_tick=200, brain=1000))])
        new = report.analyze(self.path)
        for change in (report.comparison(old, new), report.comparison(new, old)):
            self.assertNotIn("world_tick", change)
            self.assertNotIn("crowd", change)
            self.assertEqual(change["brain"]["mean_us"], 0)
        self.assertIn("crowd", report.comparison(new, new))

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
