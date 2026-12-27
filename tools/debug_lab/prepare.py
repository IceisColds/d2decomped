# SPDX-License-Identifier: GPL-3.0-or-later
"""Create instrumented copies in the build tree. Reject ambiguous hooks."""
from pathlib import Path
import argparse

SOURCES = {"solo": "autopilot_play", "act5": "offline_act5", "party": "offline_party"}


def generate(source, kind):
    seed = "kSeed" if kind == "act5" else "seed"
    leaving = "if (leaving) {" if kind == "party" else "if (decision.action != d2d::autopilot::ClientAction::none) {"
    loop = "    for (int tick = 0; tick < " + ("ticks;" if kind == "solo" else "limit;")
    point = "        world.tick(orders,"
    if source.count(loop) != 1 or source.count(point) != 1 or source.count("        " + leaving) != 1:
        raise ValueError(f"{kind}: test changed, review hooks before building")
    source = source.replace('#include "../case_input.hpp"', '#include "case_input.hpp"')
    source = '#undef NDEBUG\n#include "recorder.hpp"\n' + source
    source = source.replace(loop, f'    d2d::test::lab::Recorder lab("{kind}", {seed});\n' + loop)
    source = source.replace("        " + leaving, "        " + leaving + "\n            lab.observe(world, tick, decision);")
    source = source.replace(point, "        lab.observe(world, tick, decision, orders);\n" + point)
    end = source.index("\n    }\n", source.index(point)) + 6
    return source[:end] + "\n    lab.finish();" + source[end:]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[2]
    args.output.mkdir(exist_ok=True, parents=True)
    for kind, name in SOURCES.items():
        source = (root / "tests/game" / f"test_{name}.cpp").read_text(encoding="utf-8")
        (args.output / f"lab_{kind}.cpp").write_text(generate(source, kind), encoding="utf-8")


if __name__ == "__main__":
    main()
