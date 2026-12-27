# SPDX-License-Identifier: GPL-3.0-or-later
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

import lab


class Tests(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        for name in ("hell/one frVex", "hell/one frKira", "normal/party"):
            (self.root/name).mkdir(parents=True)
            (self.root/name/"Hero.d2s").touch()

    def test_cases(self):
        cases = lab.saved_cases(self.root, "", 30, [1, 2])
        self.assertEqual(len(cases), 6)
        self.assertEqual(len({c["name"] for c in cases}), 6)
        only = lab.saved_cases(self.root, "frVex", 30, [7])
        self.assertEqual([c["args"][1:] for c in only], [["30", "7"]])
        self.assertTrue(only[0]["args"][0].endswith("one frVex"))

    def test_refused(self):
        folder = str(self.root/"normal/party")
        for args in ([], [folder, "30"], [folder, "0", "1"], [folder, "x", "1"], [folder, "30", "1", "level=9"], [folder+"-gone", "30", "1"]):
            with self.assertRaises(ValueError):
                lab.validate(dict(name="case", mode="saved", args=args))
        lab.validate(dict(name="case", mode="saved", args=[folder, "30", "1", "lead=Hero", "out=there"]))


if __name__ == "__main__":
    unittest.main()
