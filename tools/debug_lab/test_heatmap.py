# SPDX-License-Identifier: GPL-3.0-or-later
import json
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

import heatmap as h


def frame(tick, area=111, game=0, **changes):
    row = dict(tick=tick, area=area, difficulty=0, game=game, objective="Rescue",
               heroes=[{"class": 6, "name": "Pilot", "level": 35}],
               phase="combat", deaths=0, flags=[])
    return {**row, **changes}


def recording(folder, rows, seed=4660, end=True):
    folder.mkdir(parents=True)
    records = [dict(schema=1, tick_ms=40, seed=seed, scenario="solo"), *rows]
    if end:
        records.append(dict(end_tick=rows[-1]["tick"]))
    (folder/"events.jsonl").write_text("".join(json.dumps(row)+"\n" for row in records))
    h.lab.save(folder/"run.json", dict(status="pass", case={"name": "probe"}))


class Tests(unittest.TestCase):
    def test_revisit_restart(self):
        r = h.aggregate([frame(0), frame(20, 109), frame(25), frame(40, game=1)], {})
        a = r["areas"]["0/111"]
        self.assertEqual((r["observed"], a["ticks"], a["visits"], a["longest"]), (41, 36, 3, 20))

    def test_phase_and_death(self):
        r = h.aggregate([frame(0), frame(1, phase="travel", flags=["travel_stall"]),
                         frame(6, deaths=1, flags=["death"])], {})
        a = r["areas"]["0/111"]
        self.assertEqual((a["deaths"], a["stalls"], a["phases"]["travel"]), (1, 1, 5))
        self.assertEqual(sum(a["objectives"].values()), 7)

    def test_difficulty(self):
        areas = h.aggregate([frame(0), frame(10, difficulty=1)], {})["areas"]
        self.assertEqual(len(areas), 2)
        self.assertEqual(areas["1/111"]["act"], 5)

    def test_gap(self):
        with TemporaryDirectory() as tmp:
            folder = Path(tmp)/"case"
            recording(folder, [frame(0), frame(100)])
            r = h.read_run(folder, {})
            self.assertEqual((r["observed"], r["missing"], r["areas"]["0/111"]["visits"]), (26, 75, 2))

    def test_pair(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            recording(root/"baseline", [frame(0), frame(25)])
            recording(root/"candidate", [frame(0), frame(15, 109), frame(30, 109)])
            runs = {p.name: h.read_run(p, {}) for p in root.iterdir()}
            runs["candidate"]["seed"] = 123
            h.pair_runs(runs)
            self.assertNotIn("baseline", runs["candidate"])
            runs["candidate"]["seed"] = 4660
            h.pair_runs(runs)
            areas = runs["candidate"]["areas"]
            self.assertEqual(areas["0/111"]["delta"], -11)
            self.assertNotIn("delta", areas["0/109"])

    def test_partial_and_escape(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            recording(root/"partial", [frame(0)], end=False)
            recording(root/"good", [frame(0, objective="</script><script>")])
            self.assertEqual(h.main([tmp, "--out", tmp+"/report"]), 2)
            self.assertNotIn("</script><script>", (root/"report/index.html").read_text())
            data = h.lab.load(root/"report/heatmap.json")
            self.assertEqual(list(data["excluded"]), ["partial"])
            self.assertEqual(list(data["runs"]), ["good"])


if __name__ == "__main__":
    unittest.main()
