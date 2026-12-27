# SPDX-License-Identifier: GPL-3.0-or-later
"""Generate separate equality harnesses using the checkout's current Lab and save probe."""
import importlib
import re
import sys
from pathlib import Path

LAB = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(LAB))
prepare = importlib.import_module("prepare")


def insert(source, pattern, code, *, before=False):
    matches = list(re.finditer(pattern, source, re.MULTILINE))
    if len(matches) != 1:
        raise ValueError(f"Expected one {pattern} hook, found {len(matches)}")
    match = matches[0]
    indent = match[0][:len(match[0]) - len(match[0].lstrip())]
    addition = indent + code
    replacement = addition + "\n" + match[0] if before else match[0] + "\n" + addition
    return source[:match.start()] + replacement + source[match.end():]


def generate(source, kind):
    if kind == "save":
        start = r"^ +for \(int tick = 0;.*"
        leave = r"^ +if \(decision\.action != (?:[\w:]+::)?none\) \{.*"
        end = None
    else:
        source = prepare.generate(source, kind)
        start = r"^ +d2d::test::lab::Recorder lab\(.*"
        leave = r"^ +lab\.observe\(world, tick, decision\);.*"
        end = r"^ +lab\.finish\(\);.*"
    source = insert(source, start, "d2d::test::equality::Trace equalityTrace;", before=True)
    source = insert(source, leave, "    equalityTrace.record(world, tick, decision);" if kind == "save"
                    else "equalityTrace.record(world, tick, decision);")
    source = insert(source, r"^ +world\.tick\(orders,.*\);.*", "equalityTrace.settle(world);", before=True)
    source = insert(source, r"^ +world\.tick\(orders,.*\);.*", "equalityTrace.record(world, tick, decision, orders);")
    if end is None:
        closing = source.index("\n    }\n", source.index("equalityTrace.record(world, tick, decision, orders);")) + 6
        source = source[:closing] + "\n    equalityTrace.finish();" + source[closing:]
    else:
        source = insert(source, end, "equalityTrace.finish();", before=True)
    include = '#include "trace.hpp"\n'
    if kind == "save":
        return include + source
    return insert(source, r'^#include "recorder.hpp"$', include.rstrip())


def main(root, output):
    output.mkdir(parents=True, exist_ok=True)
    paths = {kind: root / "tests/game" / f"test_{name}.cpp" for kind, name in prepare.SOURCES.items()}
    probe = root / "tools/save_trials/probe.cpp"
    if probe.is_file():
        paths["save"] = probe
    for kind, path in paths.items():
        source = generate(path.read_text(encoding="utf-8"), kind)
        (output / f"verify_{kind}.cpp").write_text(source, encoding="utf-8")


if __name__ == "__main__":
    main(Path(sys.argv[1]), Path(sys.argv[2]))
