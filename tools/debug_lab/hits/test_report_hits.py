# SPDX-License-Identifier: GPL-3.0-or-later
import csv
import json
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

import report_hits as hits


class Windows(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name) / "hits.csv"
        self.stream = self.path.open("w", newline="")
        self.addCleanup(self.stream.close)
        self.writer = csv.DictWriter(self.stream, restval=0, fieldnames=[
            "game", "tick", "hero", "hero_id", "area", "difficulty", "type", "boss", "lost",
            "event", "enemy_fire", "enemy_cold", *hits.FIELDS])
        self.writer.writeheader()

    def event(self, tick, event="hit", **fields):
        row = dict(game=0, tick=tick, hero="Vex", hero_id=1, area=111, difficulty=2,
                   type=17, boss="none", event=event, enemy_fire=99, enemy_cold=0)
        self.writer.writerow(row | fields)
        self.stream.flush()

    def analyze(self):
        return hits.analyze([self.path], {"Vex": "fire", "Nox": "cold"})

    def test_window(self):
        self.event(24, physical=25600)
        self.event(25, boss="minion", enemy_fire=100, physical=256, fire=256)
        self.event(25, "loss", lost=384)
        self.event(26, hero="Nox", hero_id=2, fire=8192)
        self.event(99, magic=512, type=19)
        self.event(99, "loss", lost=512)
        self.event(100, cold=256)
        self.event(100, "exit")
        row = self.analyze()["exits"][0]
        self.assertEqual(row["hits"], 2)
        self.assertEqual(row["life_lost"], 3.5)
        self.assertEqual(row["biggest_hit"], 2)
        self.assertEqual(row["damage_by_type"]["fire"], 1)
        self.assertEqual(row["boss_share"], .5)
        self.assertEqual(row["immune_share"], .5)
        self.assertEqual(len(row["top_attackers"]), 2)

    def test_groups(self):
        self.event(0, fire=256, enemy_fire=100)
        self.event(1, "exit")
        self.event(2, game=1, hero="Nox", cold=768, enemy_cold=99, boss="champion")
        self.event(3, "exit", game=1, hero="Nox")
        self.event(4, game=2, physical=512)
        self.event(5, "exit", game=3, difficulty=1)
        result = self.analyze()
        json.dumps(result, allow_nan=False)
        self.assertIsNone(result["exits"][-1]["boss_share"])
        pooled = [row for row in result["groups"] if row["hero"] is None]
        self.assertEqual(len(pooled), 2)
        self.assertEqual(pooled[0]["immune_share"], .25)
        self.assertEqual(pooled[0]["boss_share"], .75)

    def test_unattributed(self):
        self.event(1, "regen", lost=128, poison=128, type=-1, enemy_fire="")
        self.event(2, "exit")
        self.event(3, physical=100)
        row, = self.analyze()["exits"]
        self.assertIsNone(row["immune_share"])
        self.assertEqual(row["unknown_resist_damage"], .5)
        self.assertEqual(row["biggest_hit"], 0)


if __name__ == "__main__":
    unittest.main()
