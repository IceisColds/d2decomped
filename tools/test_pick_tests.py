# SPDX-License-Identifier: GPL-3.0-or-later
import json
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

import pick_tests as p


class Picker(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.edges = {"first":{"pilot"}, "other":{"pilot_shared"}, "pilot":{"game"}, "game":set(), "outside":{"game"}}
        self.tests = {n:{n} for n in ("first", "other", "outside")}

    def pick(self, path="code.cpp", deps=None):
        return p.select_tests(self.tests, {"first":{"choose"}}, self.edges, {"code.cpp":{"pilot"}},
                              deps or {}, [path], {path:{"choose"}})

    def test_priority(self):
        r = self.pick()
        self.assertEqual(set(r), {"first", "other"})
        self.assertLess(r["first"][0], r["other"][0])

    def test_header(self):
        t = p.ninja("tests/CMakeFiles/other.dir/t.cpp.obj: #deps 1, deps mtime 1 (VALID)\n    ../foo.hpp\n", self.root/"build")
        path = p.key("foo.hpp", self.root)
        self.assertEqual(t[path], {"other"})
        r = self.pick(path, t)
        self.assertEqual(r["other"][0], 0)
        self.assertEqual(len(r), 3)

    def test_conservative(self):
        for name in ("table.tsv", "CMakeLists.txt", "unowned.cpp"):
            self.assertEqual(set(self.pick(name)), set(self.tests))

    def test_prose(self):
        self.assertEqual(self.pick("docs/autopilot.md"), {})

    def test_related(self):
        picked = self.pick("foo.hpp", {"foo.hpp":{"first"}})
        self.assertEqual(set(picked), set(self.tests))
        self.assertEqual(set(p.related(picked)), {"first"})

    def test_cost(self):
        f = self.root/"cost"
        f.write_text("first 4 40\nother 2 30\nunknown 0 0\n---\nother\n")
        result = p.schedule(self.pick(), self.tests, p.costs(f), 1)
        self.assertEqual(result["targets"], ["first"])
        self.assertEqual(result["omitted"][0]["test"], "other")
        self.assertEqual(result["seconds"], 40)

    def test_graph(self):
        reply = self.root/"build/.cmake/api/v1/reply"
        reply.mkdir(parents=True)
        targets = [dict(name=n, id=n, jsonFile=n) for n in self.edges]
        (reply/"index-1.json").write_text(json.dumps(dict(objects=[dict(kind="codemodel",version=dict(major=2),jsonFile="model")])))
        (reply/"model").write_text(json.dumps(dict(paths=dict(source=str(self.root)), configurations=[dict(name="Release", targets=targets)])))
        for n in self.edges:
            (reply/n).write_text(json.dumps(dict(sources=[dict(path=n+".cpp")], artifacts=[dict(path=n+".exe")],
                                                dependencies=[dict(id=k) for k in self.edges[n] if k in self.edges])))
        edges, owners, outputs, _ = p.model(self.root, self.root/"build", "Release")
        self.assertIn("game", p.closure(["first"], edges))
        self.assertEqual(owners[p.key("pilot.cpp", self.root)], {"pilot"})
        self.assertEqual(outputs[p.key("first.exe", self.root/"build")], "first")

    def test_directives(self):
        folder = self.root/"tests"
        folder.mkdir()
        (folder/"test_x.cpp").write_text("// test-links: pilot game\nint main(){ choose(); }")
        (folder/"CMakeLists.txt").write_text("add_test(NAME play COMMAND python run.py $<TARGET_FILE:client>)")
        tests, links, tokens = p.inventory(self.root)
        self.assertEqual(tests["play"], {"client"})
        self.assertEqual(links["test_x"], {"pilot","game"})
        self.assertIn("choose", tokens["test_x"])

    def test_git(self):
        with patch.object(p,"command",side_effect=["abcdef\n","staged.cpp\0work.cpp\0","new.cpp\0"]):
            self.assertEqual(p.changes(self.root,"HEAD")[1], ["new.cpp","staged.cpp","work.cpp"])


if __name__ == "__main__":
    unittest.main()
