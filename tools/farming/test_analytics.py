# SPDX-License-Identifier: GPL-3.0-or-later
import tempfile
import unittest
from pathlib import Path

import analytics


class History(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.stats = Path(folder.name) / "autopilot-stats.cfg"
        self.grail = self.stats.with_name("grail-expansion-sc.log")
        self.stats.write_text(self.row(), encoding="utf-8")

    @staticmethod
    def row(hero="Vex", key="2.chaosbaal", elapsed=3600000):
        return (f"v1.{hero.encode().hex()}.{key} = {elapsed} 600000 60000 5 1 2 -50 "
                "8000 7 3 2 4 2 1 0 0\n")

    def test_group_identity(self):
        self.stats.write_text(self.row() + self.row(key="all") + self.row(elapsed=7200000)
                              + self.row("Nox") + self.row(key="1.chaosbaal"), encoding="utf-8")
        rows = analytics.report(self.stats)["rows"]
        self.assertEqual(len(rows), 3)
        self.assertEqual([row["hero"] for row in rows], ["Nox", "Vex", "Vex"])
        self.assertEqual(rows[1]["difficulty"], "Nightmare")
        self.assertEqual(rows[2]["target"], "Chaos and Baal")
        self.assertEqual(rows[2]["active_ms"], 7200000)
        self.assertEqual(rows[2]["xp"], -50)
        self.assertIsNone(rows[2]["grail"])

    def test_first_pickup_wins_even_if_identified_later(self):
        self.grail.write_text('7 0 cap "Cap" 1 300 2 "Vex" "Town" "Nox" "2.baal"\n'
                              '7 0 cap "Cap" 0 100 2 "Party hero" "River" "Vex" "2.chaosbaal"\n'
                              '5 0 cap "Set Cap" 0 200 2 "Vex" "Town" "Vex" "2.chaosbaal"\n'
                              '7 1 rin "Ring" 0 100 2 "Nox" "Town"\n'
                              '7 1 rin "Ring" 0 150 2 "Vex" "Town" "Vex" "2.chaosbaal"\n'
                              '7 2 amu "Charm" 0 100 2 "Nox" "Town" "" ""\n', encoding="utf-8")
        data = analytics.report(self.stats)
        self.assertEqual(data["rows"][0]["grail"], 2)
        self.assertIn("2 first finds", data["warnings"][0])

    def test_invalid_rows(self):
        self.stats.write_text(self.row(elapsed=1) + self.row("Other") + "v1.zz.0.a = 1\n", encoding="utf-8")
        self.grail.write_text('7 1 cap "Interrupted', encoding="utf-8")
        data = analytics.report(self.stats)
        self.assertEqual(len(data["rows"]), 1)
        self.assertEqual(len(data["warnings"]), 4)

    def test_script_escape(self):
        self.stats.write_text(self.row("</script>"), encoding="utf-8")
        page = analytics.render(analytics.report(self.stats))
        self.assertEqual(page.count("</script>"), 1)
        self.assertNotIn("/*REPORT_DATA*/", page)
        self.assertIn(r"\u003c/script>", page)

    def test_no_history(self):
        self.stats.write_text("# empty", encoding="utf-8")
        self.assertFalse(analytics.report(self.stats)["rows"])
        self.stats.unlink()
        with self.assertRaises(FileNotFoundError):
            analytics.report(self.stats)


if __name__ == "__main__":
    unittest.main()
