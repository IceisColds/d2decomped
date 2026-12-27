# SPDX-License-Identifier: GPL-3.0-or-later
"""Only edit generated copies, with exactly one match per hook."""
import importlib
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent/"debug_lab"))
prepare = importlib.import_module("prepare")

HOOKS = {
    "autopilot/route.cpp": [("PathFinder::search", "pathfinding"), ("next_hop_to", "pathfinding")],
    "autopilot/fighter.cpp": [("Fighter::choose", "targets")],
    "autopilot/gear.cpp": [("gear_score", "gear"), ("fate_of", "loot"), ("worth_picking", "loot")],
    "autopilot/brain.cpp": [("Brain::loot", "loot"), ("Brain::tick", "brain")],
    "autopilot/snapshot.cpp": [("snapshot_from", "snapshot")],
    "autopilot/assist.cpp": [("Brain::tick_party", "party"), ("Brain::assist", "party")],
    "game/world/tick.cpp": [("World::tick", "world_tick")],
    "game/gamedata/gamedata.cpp": [("finish_job", "level_load"), ("install_level", "level_load")],
    "game/gamedata/gamedata_load.cpp": [("set_map_seed", "level_load")],
    "game/ai.cpp": [("monster_update", "monster_ai"), ("path_to", "pathfinding")],
    "game/fight/missiles.cpp": [("Fight::missile_tick", "missiles"), ("Fight::fire", "missiles")],
}


def inject(text, func, category):
    # Select the scoring implementation, skipping the two-argument forwarding overload.
    first = r"const World& world, const World::Player& hero," if func == "gear_score" else ""
    pattern = r"^[\w:<>*&]+ +" + re.escape(func) + r"\(" + first + r"[^;{}]*?\)\s*(?:const\s*)?(?:->\s*\w+\s*)?\{"
    matches = list(re.finditer(pattern, text, re.M))
    if len(matches) != 1:
        raise ValueError(f"Expected one definition of {func}, found {len(matches)}")
    pos = matches[0].end()
    return text[:pos] + f"\n    ::d2d::timing::Scope profileScope(::d2d::timing::{category});" + text[pos:]


def harness(kind, source):
    text = prepare.generate(source, kind)
    pattern = r"^        (?:const )?auto decision = .*world.*;$"
    matches = list(re.finditer(pattern, text, re.M))
    if len(matches) != 1 or text.count("lab.observe(") != 2:
        raise ValueError(f"{kind} decision or observation hooks changed")
    pos = matches[0].start()
    text = text[:pos] + """        ::d2d::timing::Tick profileTick(profileLog, tick, world.level->id,
            int(world.lead().character.stats.get(d2d::d2s::kLevel)), world.fight.monsters.size());
""" + text[pos:]
    text = text.replace("    d2d::test::lab::Recorder lab(", "    ::d2d::timing::Log profileLog;\n    d2d::test::lab::Recorder lab(")
    for args in ("world, tick, decision", "world, tick, decision, orders"):
        old = f"lab.observe({args});"
        if text.count(old) != 1:
            raise ValueError("Check recorder integration")
        marker = "profileTick.leaving = true; " if args.endswith("decision") else ""
        text = text.replace(old, marker+"{ ::d2d::timing::Scope pauseProfile(::d2d::timing::excluded); "+old+" }")
    return text.replace("    lab.finish();", "    profileLog.finish();\n    lab.finish();")


def generate(root, out):
    for path, hooks in HOOKS.items():
        text = (root/"components"/path).read_text(encoding="utf-8")
        for func, category in hooks:
            text = inject(text, func, category)
        if path == "game/gamedata/gamedata.cpp":
            # Time only a real job submission, after the cache and eligibility checks.
            submit = "    builder->jobs.emplace(id, std::async("
            if text.count(submit) != 1:
                raise ValueError("Check GameData::want_level submission hook")
            text = text.replace(submit, "    ::d2d::timing::Scope profileScope(::d2d::timing::level_load);\n" + submit)
        target = out/path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text('#include "tick_timer.hpp"\n'+text, encoding="utf-8")
    for kind, name in prepare.SOURCES.items():
        text = (root/f"tests/game/test_{name}.cpp").read_text(encoding="utf-8")
        (out/f"lab_{kind}.cpp").write_text('#undef NDEBUG\n#include "tick_timer.hpp"\n'+harness(kind, text), encoding="utf-8")


if __name__ == "__main__":
    generate(Path(sys.argv[1]), Path(sys.argv[2]))
