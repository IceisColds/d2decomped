# SPDX-License-Identifier: GPL-3.0-or-later
import json
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

import compare_trials as trials


class Comparison(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.dirs = [Path(temp.name) / name for name in ("base", "one", "two")]
        for folder in self.dirs:
            folder.mkdir()

    def log(self, folder, key, tick=1500, events=""):
        path = self.dirs[folder] / (key + ".log")
        path.write_text(f"Tick 0 level 3 area 2 objective Farm\n{events}"
                        f"Tick {tick} level 3 area 2 objective Farm\nTick 99999 level 3 area 2 objective Chicken")
        return path

    def test_events(self):
        path = self.log(0, "Vex__A__1", events="Tick 3 level 3 area 2 objective Chicken soup\n"
                        "Tick 4 level 3 area 2 objective Chicken\nTick 5 level 3 area 2 objective Chicken\n"
                        "the player died\nVex killed goat (+1,210 exp)\nreward (+30 exp)\n")
        row, notes = trials.read_game(path)
        self.assertEqual((row["exits_per_hour"], row["xp_per_minute"], row["deaths"]), (60, 1210, 1))
        self.assertIn("ignored unfinished final line", notes)

    def test_pairs(self):
        for key in ("Vex__A__1", "Nox__A__1", "Vex__B__2"):
            self.log(0, key)
        self.log(1, "Vex__A__1", 3000, "Vex killed goat (+20 exp)\n")
        self.log(1, "Nox__A__1")
        self.log(2, "Vex__B__2")
        self.log(2, "Nox__A__5")
        data = trials.analyze(self.dirs)
        json.dumps(data, allow_nan=False)
        first, second = data["comparisons"]
        self.assertEqual(len(first["rows"]), 5)
        self.assertEqual(first["baseline_only"], [("Vex", "B", 2)])
        self.assertEqual(second["candidate_only"], [("Nox", "A", 5)])
        diff = first["rows"][0]["differences"]["xp_per_minute"]
        self.assertEqual((diff["mean_difference"], diff["standard_error"], diff["better"]), (5, 5, 1))
        self.assertIn("under 2", diff["warning"])
        row = second["rows"][0]
        self.assertIsNone(row["differences"]["deaths"]["standard_error"])
        self.assertIn("fewer", row["warning"])

    def test_eight_pairs(self):
        for seed in range(8):
            name = f"Vex__A__{seed}"
            self.log(0, name, events="the player died\nTick 60 level 3 area 2 objective Chicken\n")
            self.log(1, name, events="Vex killed fallen (+1 exp)\n")
        row = trials.analyze(self.dirs[:2])["comparisons"][0]["rows"][0]
        self.assertIsNone(row["warning"])
        for diff in row["differences"].values():
            self.assertEqual(diff["better"], 8)
            self.assertEqual(diff["standard_error"], 0)
            self.assertIsNone(diff["warning"])

    def test_empty_and_broken(self):
        self.log(0, "A__B__1", 0)
        self.log(1, "A__B__1")
        trial = trials.analyze(self.dirs)
        self.assertTrue(trial["warnings"])
        self.assertFalse(trial["comparisons"][0]["rows"])
        self.assertTrue(trial["comparisons"][1]["warnings"])
        self.log(1, "A__B__01")
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            trials.load(self.dirs[1])


if __name__ == "__main__":
    unittest.main()
