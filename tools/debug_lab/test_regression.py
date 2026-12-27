# SPDX-License-Identifier: GPL-3.0-or-later
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

import regression as r


def frame(tick=0, **changes):
    base = dict(tick=tick, game=0, flags=[], seals=0, difficulty=1, rescue=[0, 0, 0])
    return {**base, **changes}


def party(t, x, game=0):
    hero = dict(id=1, ghost=False, hp=10, area=1, x=0, y=0)
    return frame(t, game=game, heroes=[hero, dict(hero, id=2, x=x)])


class Tests(unittest.TestCase):
    def test_suite(self):
        cases = r.lab.load(r.HERE / "regression.json")
        r.validate(cases)
        with self.assertRaises(ValueError):
            r.validate(cases + cases)

    def test_rescue(self):
        frames = [frame()]
        self.assertEqual(r.assess("rescue", frames)["status"], "uncovered")
        frames.append(frame(25, rescue=[0, 1, 0], cage=[["door", 30]], pets=[[1, 101, 21, 30]]))
        self.assertEqual(r.assess("rescue", frames)["status"], "pass")
        frames.extend([frame(26, rescue=[0, 1, 1]), frame(27, game=1)])
        result = r.assess("rescue", frames)
        self.assertEqual((result["tick"], result["pet_skills_targeting_doors"]), (26, [21]))

    def test_seals(self):
        for count, state in [(0, "uncovered"), (4, "fail"), (5, "pass")]:
            self.assertEqual(r.assess("seals", [frame(seals=count), frame(25, game=1)])["status"], state)

    def test_progress(self):
        self.assertEqual(r.assess("hell", [frame(difficulty=2)])["status"], "uncovered")
        self.assertEqual(r.assess("hell", [frame()])["status"], "fail")
        frames = [frame(), frame(25, difficulty=2)]
        self.assertEqual(r.assess("hell", frames)["status"], "pass")
        self.assertEqual(r.assess("hell", frames+[frame(26, flags=["protected_sale_order"])])["status"], "fail")

    def test_party(self):
        for last, state in [(party(25, 1), "pass"), (party(25, 1, 1), "uncovered"),
                            (party(2250, 60), "fail"), (party(2000, 60), "uncovered")]:
            self.assertEqual(r.assess("party", [party(0, 60), last])["status"], state)

    def test_pairs(self):
        self.assertEqual(r.verdict("pass", "skipped"), "incomplete")
        self.assertEqual(r.verdict("pass", "fail"), "fixed")
        self.assertEqual(r.verdict("fail", "fail"), "still failing")
        self.assertEqual(r.verdict("fail", "pass"), "regression")

    def test_failed_launch(self):
        with TemporaryDirectory() as d:
            self.assertEqual(r.main(["--bin", d, "--out", d+"/report", "--only", "protected-gear"]), 2)

    def test_native(self):
        with TemporaryDirectory() as d, patch.object(r.subprocess, "run") as run:
            for code, expected in [(0, "pass"), (77, "skipped"), (1, "fail")]:
                run.return_value.returncode = code
                outcome = r.native(Path(d)/str(code), Path(d), "ring_fates", 1)
                self.assertEqual(outcome["status"], expected)


if __name__ == "__main__":
    unittest.main()
