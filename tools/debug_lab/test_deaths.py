# SPDX-License-Identifier: GPL-3.0-or-later
import json
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

import deaths


def frame(t, hp=100, count=0, **changes):
    hero = dict(name="Test", id=1, hp=hp, max_hp=100, mana=25, x=0, y=0, area=111, ghost=False)
    return dict(dict(tick=t, game=0, area=111, deaths=count, flags=[], heroes=[hero],
                     difficulty=1, phase="combat", objective="Fight", enemies=[],
                     commands=[dict(player=1, op="skill", skill=42)]), **changes)


def write(path, rows):
    path.write_text("".join(json.dumps(r)+"\n" for r in rows))


class Tests(unittest.TestCase):
    def test_window(self):
        rows = [frame(t) for t in range(300)]
        rows.extend([frame(300, 20), frame(301, 0, 1, flags=["death"]), frame(302, 0, 1)])
        window, source = list(deaths.incidents(rows, []))[0]
        report = deaths.describe(window, source)
        self.assertEqual(len(window), 251)
        self.assertEqual(report["first_low_hp"], 300)
        self.assertEqual(report["largest_drop"]["loss"], 80)
        self.assertEqual(report["last_orders"][-1]["tick"], 300)

    def test_restart_and_area(self):
        for kwargs in [dict(area=108), dict(game=2)]:
            history, source = next(deaths.incidents([frame(0), frame(2, 0, 1, **kwargs)], []))
            report = deaths.describe(history, source)
            self.assertEqual(source, "counter increase")
            self.assertIsNone(report["largest_drop"])
            self.assertEqual(report["last_orders"], [])

    def test_sparse(self):
        warnings = []
        history, source = next(deaths.incidents([frame(0), frame(25, 0, 2)], warnings))
        self.assertTrue(warnings)
        self.assertEqual(deaths.describe(history, source)["missing_ticks"], 24)

    def test_no_inferred_death(self):
        self.assertFalse(list(deaths.incidents([frame(0, 1), frame(1, 0)], [])))

    def test_flight(self):
        found = list(deaths.incidents([frame(0), frame(1, 20, flags=["flight"]), frame(2, 20)], []))
        self.assertEqual([(rows[-1]["tick"], source) for rows, source in found], [(1, "flight")])

    def test_two_deaths(self):
        rows = [frame(0), frame(1, 0, 1), frame(2, 100, 1), frame(3, 0, 2)]
        self.assertEqual(len(list(deaths.incidents(rows, []))), 2)

    def test_merge(self):
        with TemporaryDirectory() as tmp:
            folder = Path(tmp)
            end = frame(25, 0, 1, flags=["death"], objective="</script>")
            events = [dict(schema=1, tick_ms=40), frame(0), end]
            write(folder/"events.jsonl", events + [dict(end_tick=25)])
            write(folder/"detail.jsonl", [frame(0), frame(20), end])
            report = deaths.analyze(folder, folder/"out")
            self.assertEqual(len(report["incidents"]), 1)
            self.assertEqual(report["incidents"][0]["observations"], 3)
            self.assertFalse(report["warnings"])
            self.assertNotIn('"objective": "</script>"', (folder/"out/death-25.html").read_text())
            write(folder/"events.jsonl", events)
            self.assertEqual(deaths.main([tmp, "--out", tmp+"/partial"]), 2)
            write(folder/"detail.jsonl", [frame(25)])
            with self.assertRaises(ValueError):
                deaths.analyze(folder, folder/"conflict")


if __name__ == "__main__":
    unittest.main()
