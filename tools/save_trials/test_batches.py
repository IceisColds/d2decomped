# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import csv
import hashlib
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

import batches


class Pairs(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)

    def make(self, name, rows):
        path = self.root/name
        with path.open("w", newline="") as out:
            writer = csv.writer(out)
            writer.writerow(batches.COLUMNS)
            for save, seed, gain in rows:
                writer.writerow([str(save)*64,seed,10,1000,1000+gain,2,3,4])
        return batches.load(path)

    def test_equal_weight(self):
        a = self.make("a", [(1,1,10),(1,2,30),(2,1,10)])
        b = self.make("b", [(2,1,110),(1,2,30),(1,1,10)])
        r = batches.compare(a,b)
        m = r["metrics"]["xp_per_minute"]
        self.assertEqual(m["delta"], 5)
        self.assertAlmostEqual(m["game_sd"], 2**.5)
        self.assertTrue(m["larger_than_game_sd"])
        self.assertEqual(r["pairs"],3)

    def test_no_variance_estimate(self):
        a = self.make("a", [(1,1,10)])
        b = self.make("b", [(1,1,20),(2,1,20)])
        r = batches.compare(a,b)
        self.assertIsNone(r["metrics"]["deaths"]["larger_than_game_sd"])
        self.assertIsNone(r["metrics"]["deaths"]["holm_p"])
        self.assertEqual(r["unmatched"][0]["only"],"candidate")

    def test_wrong_duration(self):
        a = self.make("a", [(1,1,10)])
        b = self.make("b", [(1,1,10)])
        next(iter(b.values()))["minutes"] = 11
        with self.assertRaises(ValueError):
            batches.compare(a,b)

    def test_duplicate(self):
        with self.assertRaises(ValueError):
            self.make("a",[(1,1,10),(1,1,30)])

    def test_sign_flip(self):
        self.assertEqual(batches.sign_test([1]*8), 2/256)
        self.assertEqual(batches.sign_test([3,-3]),1)
        a = self.make("a", [(n,1,10) for n in range(8)])
        b = self.make("b", [(n,1,20) for n in range(8)])
        self.assertEqual(batches.compare(a,b)["metrics"]["xp_per_minute"]["holm_p"], 8/256)

    def test_isolation(self):
        original = self.root/"Hero.d2s"
        original.write_bytes(b"synthetic")
        args = argparse.Namespace(probe=Path(__file__), saves=self.root, minutes=1,
                                  timeout=1, jobs=2, seeds=[3,7], out=self.root/"data.csv")
        def fake(cmd, cwd, **kwargs):
            staged = cwd/"start.d2s"
            self.assertEqual(staged.read_bytes(),b"synthetic")
            staged.write_bytes(b"changed")
            (cwd/"metrics.txt").write_text("0 30 0 2 3")
        with patch.object(batches.subprocess,"run",side_effect=fake):
            self.assertEqual(batches.collect(args),0)
        self.assertEqual(original.read_bytes(),b"synthetic")
        self.assertEqual(len(batches.load(args.out)),2)
        self.assertIn((hashlib.sha256(b"synthetic").hexdigest(),3),batches.load(args.out))


if __name__ == "__main__":
    unittest.main()
