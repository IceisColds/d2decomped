# SPDX-License-Identifier: GPL-3.0-or-later
import area_report as report
import json
import unittest
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
from tempfile import TemporaryDirectory


def tick(number, area=43, label="Level up to 81"):
    return f"Tick {number} level 80 area {area} objective {label}\n"


class Areas(unittest.TestCase):
    def test_chicken(self):
        rows, _, _ = report.parse(StringIO(tick(0) + "(+1234 exp)\n" + tick(100, label="Chicken")
                                           + "noise\n" + tick(200, label="Chicken again") + tick(1500, 1)))
        value = rows[None, 43, "Level up to 81"]
        self.assertEqual((value.exits, value.xp, value.ticks), (1, 1234, 1500))

    def test_cut(self):
        rows, _, warnings = report.parse(StringIO(tick(0) + tick(10) + "Tick 20 level 80 area 43 objective Chicken"))
        self.assertTrue(warnings)
        self.assertEqual(report.aggregate(rows), report.Totals(10))

    def test_empty(self):
        rows, repeats, warnings = report.parse([])
        self.assertFalse(rows or repeats)
        self.assertTrue(warnings)

    def test_first(self):
        rows, _, _ = report.parse([tick(0, label="Chicken")])
        value = rows[None, 43, "(unknown)"]
        self.assertEqual(value.exits, 1)
        self.assertIsNone(value.figures()["exits_per_hour"])

    def test_town_after_every_exit(self):
        gap = 20 * report.MINUTE
        for pause in (gap - 1, gap, gap + 1):
            lines = []
            for start in (1, 1 + 2*gap + pause):
                for offset in (0, gap, 2*gap):
                    when = start + offset
                    lines.extend((tick(when-1), tick(when, label="Chicken"), tick(when+1, 1)))
            rows, repeats, _ = report.parse(lines)
            self.assertEqual(rows[None, 43, "Level up to 81"].exits, 6)
            self.assertEqual((None, 43) in repeats, pause > gap)

    def test_spells_are_per_area(self):
        lines = []
        for minute, area in ((1, 43), (2, 43), (3, 43), (15, 44), (24, 43), (25, 43), (26, 43)):
            when = minute * report.MINUTE
            lines.extend((tick(when, area, "Chicken"), tick(when+1, 1)))
        self.assertEqual(report.parse(lines)[1], {(None, 43)})
        self.assertFalse(report.parse(lines[:-2])[1])

    def test_pooled_saves_and_output(self):
        with TemporaryDirectory() as tmp:
            folders = []
            for side in (0, 1):
                folder = Path(tmp) / str(side)
                folder.mkdir()
                folders.append(str(folder))
                for hero, seeds, gain in (("Vex", 3, 10), ("Nox", 1, 50)):
                    for seed in range(seeds):
                        path = folder / f"{hero}__save{hero}__{seed}.log"
                        path.write_text(tick(0) + f"(+{10+side*gain} exp)\n" + tick(1500))

            def render(*options):
                output = StringIO()
                with redirect_stdout(output):
                    report.main([*folders, *options])
                return output.getvalue()

            summary = render()
            self.assertEqual(summary.count("Unknown difficulty"), 2)
            self.assertIn("All heroes 4 games paired across 2 saves", summary)
            self.assertNotIn("Level up to 81", summary)
            self.assertIn("All heroes area 43", render("--full"))
            self.assertIn("Level up to 81", render("--full"))
            data = json.loads(render("--json"))
            self.assertEqual(data, json.loads(render("--full", "--json")))
            rows = data["comparisons"][0]["rows"]
            pooled = [row for row in rows if row["hero"] is None]
            self.assertEqual([row["area"] for row in pooled], [None, 43])
            for row in pooled:
                self.assertEqual((row["games"], row["saves"]), (4, 2))
                metric = row["metrics"]["xp_per_minute"]
                self.assertEqual(metric["delta"], 30)
                self.assertEqual(metric["p"], 0.5)

    def test_known_difficulty(self):
        with TemporaryDirectory() as tmp:
            path = Path(tmp) / "Vex.log"
            path.write_text(tick(0).replace("objective", "diff 2 objective") + tick(1500))
            games, warnings = report.batch(Path(tmp), False)
            self.assertFalse(warnings)
            self.assertEqual(report.summarize(games)[0]["diff"], 2)

    def test_worst_first(self):
        totals = {("Vex", 2, area, None): report.Totals(1500, exits, 0)
                  for area, exits in ((43, 6), (44, 9), (None, 15))}
        rows = report.summarize({("save", 1): ("Vex", totals, {(2, 43), (2, 44)})})
        batch = dict(name="sample", games=1, weak=True, rows=rows, warnings=[])
        output = StringIO()
        with redirect_stdout(output):
            report.show(dict(batches=[batch], comparisons=[]))
        summary = output.getvalue()
        self.assertLess(summary.index("area 44"), summary.index("area 43"))
        self.assertEqual(summary.count("REPEAT"), 2)

    def test_thresholds(self):
        for minutes, exits, xp, expected in ((15, 3, 90, True), (14, 3, 90, False),
                                              (15, 2, 90, False), (15, 3, 100, False)):
            totals = {("Vex", 2, 43, None): report.Totals(minutes*1500, exits, xp),
                      ("Vex", 2, None, None): report.Totals((minutes+15)*1500, exits+1, xp+100)}
            rows = report.summarize({("save", 1): ("Vex", totals, set())})
            self.assertEqual(rows[-1]["poor"], expected)

    def test_three_batches(self):
        with TemporaryDirectory() as tmp:
            paths = []
            for index in range(3):
                path = Path(tmp) / str(index)
                path.mkdir()
                paths.append(str(path))
                for seed in range(index, index+5):
                    (path / f"Vex__start__{seed}.log").write_text(tick(0) + f"(+{10+index} exp)\n" + tick(1500))
            output = StringIO()
            with redirect_stdout(output):
                report.main([*paths, "--json"])
            first, second = json.loads(output.getvalue())["comparisons"]
            self.assertEqual(first["games"], 4)
            self.assertFalse(first["weak"])
            self.assertEqual(second["games"], 3)
            self.assertTrue(second["weak"])
            self.assertEqual(second["rows"][0]["metrics"]["xp_per_minute"]["delta"], 2)


if __name__ == "__main__":
    unittest.main()
