# SPDX-License-Identifier: GPL-3.0-or-later
import json
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

import overnight as night
from test_heatmap import frame as sample, recording


def frame(tick):
    row = sample(tick)
    row["heroes"][0]["id"] = 1
    return row


class Tests(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.out = self.root/"report"

    def test_matrix(self):
        cases = night.matrix([4660, 8128, 17489], 330)
        self.assertEqual(len({c["name"] for c in cases}), 21)
        self.assertEqual({c["args"][0] for c in cases}, set("0123456"))
        for seeds in ([], [4, 4], [0], [1000001]):
            with self.assertRaises(ValueError):
                night.matrix(seeds, 1)

    def test_import(self):
        recording(self.root/"one", [frame(0), frame(25)])
        self.assertEqual(night.report(self.root, self.out, "</script><script>"), 0)
        self.assertNotIn("</script><script>", (self.out/"index.html").read_text())
        self.assertEqual(night.lab.load(self.out/"dashboard.json")["runs"][0]["hero"], "Assassin")

    def test_incomplete_pair(self):
        recording(self.root/"baseline", [frame(0)])
        recording(self.root/"candidate", [frame(0)], seed=1)
        self.assertEqual(night.report(self.root, self.out, "Demo"), 2)

    def test_missing_plan(self):
        recording(self.root/"one", [frame(0)])
        night.lab.save(self.root/"plan.json", dict(cases=night.matrix([42], 1), builds=["candidate"], checks=True))
        self.assertEqual(night.report(self.root, self.out, "Demo"), 2)
        self.assertEqual(len(night.lab.load(self.out/"dashboard.json")["issues"]), 15)

    def test_regression(self):
        recording(self.root/"one", [frame(0)])
        night.lab.save(self.root/"results.json", {"example": dict(verdict="regression",
                       candidate=dict(reason="Loss", tick=35))})
        self.assertEqual(night.report(self.root, self.out, "Demo"), 1)

    def test_gaps(self):
        recording(self.root/"one", [frame(0), frame(80)])
        self.assertEqual(night.report(self.root, self.out, "Demo"), 2)

    def test_missing_binary(self):
        self.assertEqual(night.main(["run", "--bin", str(self.root), "--out", str(self.out),
                                     "--seeds", "12", "--minutes", "1"]), 2)
        self.assertEqual(len(json.loads((self.out/"progress.json").read_text())), 7)


if __name__ == "__main__":
    unittest.main()
