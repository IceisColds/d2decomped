# SPDX-License-Identifier: GPL-3.0-or-later
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import diff_saves as diff


def item(uid=10, panel=1, col=0):
    return dict(code="rin", uid=uid, place=[0,0,panel,col,0], quality=6, ilvl=20, contents=[])


class Items(unittest.TestCase):
    def test_reordered(self):
        a = [item(1),item(2)]
        self.assertEqual(diff.diff_items({"hero":a},{"hero":a[::-1]}), [])

    def test_transfer(self):
        changes = diff.diff_items({"hero":[item()]},{"corpse":[item()]})
        self.assertEqual(len(changes), 1)
        self.assertEqual(changes[0]["kind"], "moved")
        self.assertIn("corpse", changes[0]["destination"])

    def test_socket(self):
        a, b = item(), item()
        b["contents"].append(item(3))
        changes = diff.diff_items({"hero":[a]},{"hero":[b]})
        self.assertIn("contents", changes[0]["fields"])

    def test_duplicate(self):
        for uid in (0, 55):
            a = [item(uid),item(uid,col=1)]
            b = [item(uid),item(uid,panel=5)]
            changed = diff.diff_items({"hero":a},{"hero":b})
            self.assertEqual([x["kind"] for x in changed], ["ambiguous"])

    def test_removed(self):
        self.assertEqual(diff.diff_items({"hero":[item(),item()]},{"hero":[item()]})[0]["kind"], "missing")

    def test_wrong_hero(self):
        with self.assertRaises(ValueError):
            diff.compare({"class":0,"name":"A"},{"class":0,"name":"B"})


@unittest.skipUnless(os.getenv("SAVE_DIFF_READER") and os.getenv("SAVE_DIFF_FIXTURE"), "Build the reader and fixture")
class Native(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.before = self.folder/"before snapshot.d2s"
        self.after = self.folder/"after snapshot.d2s"
        fixture = os.environ["SAVE_DIFF_FIXTURE"]
        self.before.write_bytes(subprocess.check_output([fixture]))
        self.after.write_bytes(subprocess.check_output([fixture,"after"]))
        for name in ("armor","weapons","misc","ItemTypes"):
            (self.folder/(name+".txt")).write_text("code\ttype\nzzz\tzzz\n")
        (self.folder/"ItemStatCost.txt").write_text("ID\tCSvBits\n"+"".join(f"{i}\t16\n" for i in range(16)))
        (self.folder/"Levels.txt").write_text("Waypoint\tLevelName\n33\tSample Highlands\n")
        (self.folder/"Skills.txt").write_text("skill\tcharclass\n"+"".join(f"Sample{i}\tass\n" for i in range(30)))

    def run_tool(self,*options):
        proc = subprocess.run([sys.executable, "-B", Path(diff.__file__), self.before, self.after,
                               "--reader", os.environ["SAVE_DIFF_READER"], "--tables", self.folder,
                               "--json", *options], capture_output=True)
        self.assertEqual(proc.returncode, 0, proc.stderr.decode())
        return json.loads(proc.stdout)

    def test_read_only(self):
        def snapshot():
            return {p.name:(p.read_bytes(),p.stat().st_mtime_ns) for p in self.folder.iterdir()}
        originals = snapshot()
        data = self.run_tool()
        self.assertEqual(snapshot(), originals)
        self.assertEqual(data["attributes"]["strength"], [75,80])
        self.assertEqual(data["skills"]["Sample0 [0]"], [1,2])
        self.assertEqual(data["items"][0]["uid"], 73)
        self.assertIn("right ring", data["items"][0]["origin"])
        self.assertIn("personal stash", data["items"][0]["destination"])
        self.assertEqual(data["quests"][0]["quest"], 36)
        self.assertEqual(data["waypoints"][0]["index"], 33)
        self.assertEqual(data["waypoints"][0]["label"], "Sample Highlands")
        diff.render(data)

    def test_header(self):
        data = self.run_tool("--header-only")
        self.assertTrue(data["header_only"])
        self.assertEqual(data["header"]["level"], [35,36])
        self.assertEqual(data["items"], [])

    def test_corrupt(self):
        data = self.after.read_bytes()
        for bad in (data[:52],data[:-1],data[:50]+bytes([data[50]^1])+data[51:]):
            result = subprocess.run([os.environ["SAVE_DIFF_READER"]], input=bad, capture_output=True)
            self.assertEqual(result.returncode,2)
            self.assertFalse(result.stdout)


if __name__ == "__main__":
    unittest.main()
