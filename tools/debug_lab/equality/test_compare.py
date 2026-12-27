# SPDX-License-Identifier: GPL-3.0-or-later
import compare
import csv
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch



class Equality(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name)
        self.before = self.make("before")
        self.after = self.make("after")

    def make(self, name, change=None):
        folder = self.path / name
        folder.mkdir()
        case = dict(name="highlands", mode="save", save_sha256="1"*64, minutes=1)
        run = dict(status="pass", case=case)
        report = dict(status="pass", header=dict(seed=4660), ticks=12)
        (folder / "run.json").write_text(json.dumps(run))
        (folder / "performance.json").write_text(json.dumps(report))
        if change is not None:
            env = dict(os.environ, D2D_LAB_DIR=str(folder), D2D_VERIFY_TICK="7")
            subprocess.run([os.environ["VERIFY_FIXTURE"], change], env=env, check=True)
        else:
            with (folder / "state.csv").open("w", newline="") as stream:
                writer = csv.writer(stream)
                writer.writerow(compare.HEADER)
                for tick in range(12):
                    writer.writerow([int(tick >= 5), tick, 4660, 4660, *(["abc"]*9)])
        return folder

    def edit(self, tick, key, value):
        path = self.after / "state.csv"
        with path.open(newline="") as stream:
            records = list(csv.DictReader(stream))
        records[tick][key] = value
        with path.open("w", newline="") as stream:
            writer = csv.DictWriter(stream, fieldnames=compare.HEADER)
            writer.writeheader()
            writer.writerows(records)

    def test_identical(self):
        code, message = compare.compare(self.before, self.after)
        self.assertEqual(code, 0)
        self.assertIn("12 ticks matched", message)

    def test_first_change_stops_before_bad_tail(self):
        self.edit(7, "monsters", "abd")
        self.edit(8, "rng", "invalid")
        code, message = compare.compare(self.before, self.after)
        self.assertEqual(code, 1)
        self.assertIn("highlands game 2 tick 7 monsters", message)

    def test_commands_before_outcome(self):
        self.edit(1, "players", "1")
        self.edit(1, "commands", "2")
        self.assertIn("tick 1 commands", compare.compare(self.before, self.after)[1])

    def test_every_group(self):
        for group in compare.GROUPS:
            with self.subTest(group=group):
                self.edit(4, group, "0")
                self.assertIn(f"tick 4 {group}", compare.compare(self.before, self.after)[1])
                self.edit(4, group, "abc")

    def test_metadata(self):
        for filename, value in (("run.json", "1"*64), ("performance.json", "4660")):
            path = self.after / filename
            original = path.read_text()
            path.write_text(original.replace(value, "2"*len(value)))
            with self.assertRaisesRegex(ValueError, "Different case"):
                compare.compare(self.before, self.after)
            path.write_text(original)

    def test_restart_seed(self):
        self.edit(5, "game_seed", "999")
        self.assertIn("tick 5 game_seed differs", compare.compare(self.before, self.after)[1])

    def test_incomplete(self):
        path = self.after / "state.csv"
        path.write_text("\n".join(path.read_text().splitlines()[:-1]) + "\n")
        with self.assertRaisesRegex(ValueError, "Incomplete"):
            compare.compare(self.before, self.after)

    def test_loader_diagnostic(self):
        self.edit(1, "loading", "1")
        code, message = compare.compare(self.before, self.after)
        self.assertEqual(code, 0)
        self.assertIn("links first differed at tick 1", message)
        self.edit(6, "rooms", "0")
        self.assertIn("tick 6 rooms", compare.compare(self.before, self.after)[1])

    def test_save_staging(self):
        args = compare.argparse.Namespace(save=self.path / "source.d2s", name="case", out=self.path / "result",
                                          before=self.path, after=self.path, minutes=1, seed=4660, timeout=30)
        args.save.write_bytes(b"fake save")
        paths = []

        def probe(command, *, cwd, env, check, **kwargs):
            self.assertTrue(check)
            self.assertEqual(command[1:], ["1", "4660"])
            self.assertEqual((cwd / "start.d2s").read_bytes(), b"fake save")
            (cwd / "start.d2s").write_bytes(b"changed")
            paths.append(cwd)
            with (Path(env["D2D_LAB_DIR"]) / "state.csv").open("w", newline="") as stream:
                writer = csv.writer(stream)
                writer.writerow(compare.HEADER)
                for tick in range(1500):
                    writer.writerow([0, tick, 4660, 4660, *(["123"]*9)])

        with patch.object(compare.subprocess, "run", probe):
            self.assertEqual(compare.run_save(args)[0], 0)
        self.assertEqual(len(paths), 2)
        self.assertTrue(all(not path.exists() for path in paths))
        self.assertEqual(args.save.read_bytes(), b"fake save")

    @unittest.skipUnless(os.environ.get("VERIFY_FIXTURE"), "Set VERIFY_FIXTURE for the C++ fixture")
    def test_real_hashes(self):
        reference = self.make("reference", "baseline")
        self.assertEqual(compare.compare(reference, self.make("repeat", "baseline"))[0], 0)
        for change, group, field in (("corpse", "monsters", "unit/key 41 field corpse_used"),
                                     ("high", "rng", "unit/key 42 field monster"),
                                     ("float", "missiles", "field velocity"),
                                     ("stamp", "rooms", "field room_stamp"),
                                     ("order", "monsters", "unit/field 41 id -> 42 id")):
            with self.subTest(change=change):
                code, message = compare.compare(reference, self.make(change, change))
                self.assertEqual(code, 1)
                self.assertIn(f"game 2 tick 7 {group}", message)
                self.assertIn(field, message)


if __name__ == "__main__":
    unittest.main()
