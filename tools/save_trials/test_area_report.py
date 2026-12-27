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

    def test_repeats(self):
        for away in (0, 1):
            lines = []
            for start in (0, 10 + away):
                if start:
                    lines.append(tick(10, 1))
                for offset in (0, 2, 4):
                    lines.extend((tick(start+offset), tick(start+offset+1, label="Chicken")))
            _, repeats, _ = report.parse(lines)
            self.assertEqual((None, 43) in repeats, bool(away))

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
