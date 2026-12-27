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
    "game/world/tick.cpp": [
        ("World::tick", "world_tick"), ("World::tick_level", "world_tick"),
        ("World::hand_out_announced", "messages"), ("World::hand_statuses", "messages"),
    ],
    "game/fight/tick.cpp": [
        ("Fight::world", "crowd_track"), ("Fight::restamp", "restamp"),
        ("Fight::crowd", "crowd"), ("Fight::crowd_around", "crowd"),
        ("Fight::rooms_up", "rooms"), ("Fight::monster_auras", "auras"),
    ],
    "game/gamedata/gamedata.cpp": [("finish_job", "level_load"), ("install_level", "level_load")],
    "game/gamedata/gamedata_load.cpp": [("set_map_seed", "level_load")],
    "game/ai.cpp": [("monster_update", "monster_ai"), ("path_to", "pathfinding")],
    "game/fight/missiles.cpp": [("Fight::missile_tick", "missiles"), ("Fight::fire", "missiles")],
}


# Anchors start complete statements. A phase lasts to the next anchor in
# the same function. A named local scope ends at the enclosing block.
PHASES = {
    "game/world/tick.cpp": ("World::tick_level", [
        ("Crowd drop_crowd;", "crowd"),
        ("fight.update_fighters(", "fighters"),
        ("spring_traps(", "objects"),
        ("Crowd crowd;", "crowd"),
        ("bool in_moor =", "world_tick"),
        ("drop_wirt_gold(", "players"),
        ("Crowd walk_crowd =", "crowd"),
        ("std::vector<Command> cmds;", "players"),
        ("if (actor->player.walking && (actor->pmode", "collision", "profileWalk"),
        ("in_moor = !in_town(level);", "players"),
        ("using ActAlert =", "npcs"),
        ("std::vector<std::pair<float, float>> before_fight;", "world_tick"),
        ("companion_turn(", "players"),
        ("fissure_frame(*level,", "objects"),
        ("den_count(", "players"),
        ("for (const auto& kill : hosted_quests", "quests"),
        ("for (const auto& quake :", "messages"),
        ("credit_party([&] {\n            act1_update();", "quests"),
        ("each_player([&](Player&) { cross_level();", "rooms"),
        ("init_new_objects();", "objects"),
        ("ground_rooms_up();", "rooms"),
        ("each_player([&](Player&) { if (!fight.dead()) fight.apply_regen", "states"),
        ("raise_step(", "world_tick"),
    ]),
    "game/fight/tick.cpp": ("Fight::world", [
        ("bool same = monsters.data()", "crowd_track", "profileLive"),
        ("spawning.each_unit =", "death_rings"),
        ("if (now_ms >= acting.curses", "states"),
        ("restamp();", "foes"),
        ("std::vector<Monster> born;", "monster_loop"),
        ("const auto monster_blows =", "combat"),
        ("monster_dots(", "states"),
        ("monster_states(", "states"),
        ("aura_pulse(", "auras"),
        ("for (std::size_t slot = side.pets;", "pets"),
        ("player_shots(", "missile_step"),
        ("missile_tick(", "missile_step"),
        ("monster_foes(true);", "foes"),
        ("for (const auto& side : sides) foes[side.at].mana", "missile_step"),
        ("for (const auto& flown : flying)", "messages"),
        ("std::ranges::move(pending,", "missile_step"),
        ("hurt_side(std::span(foes)", "combat"),
        ("for (std::size_t slot = side.pets;", "pets", "profilePetHits"),
        ("if (in_moor) reanimate_rise(", "pets"),
    ]),
}


def split_phases(text, function, markers):
    if function == "World::tick_level":
        hook = "        auto sweep_rooms = [&] {"
        if text.count(hook) != 1:
            raise ValueError("Check World::tick room sweep")
        text = text.replace(hook, hook + "\n            ::d2d::timing::Scope profileSweep(::d2d::timing::room_sweep);")
    start = text.index("auto " + function + "(")
    end = text.index("\nauto ", start + 1)
    body = text[start:end]
    insertions = []
    for anchor, category, *local in markers:
        hits = list(re.finditer(r"^( +)" + re.escape(anchor), body, re.M))
        candidates = [hit for hit in hits if not insertions or hit.start() > insertions[-1][0]]
        expected = sum(item[0] == anchor for item in markers)
        if len(hits) != expected or not candidates:
            raise ValueError(f"Check {function} phase at {anchor!r} (expected {expected}, found {len(hits)})")
        hit = candidates[0]
        op = f"::d2d::timing::Scope {local[0]}" if local else "profileScope.phase"
        insertions.append((hit.start(), f"{hit[1]}{op}(::d2d::timing::{category});\n"))
    for pos, code in reversed(insertions):
        body = body[:pos] + code + body[pos:]
    return text[:start] + body + text[end:]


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
    text = text[:pos] + """        std::size_t profileLiving = 0;
        for (const auto& entry : world.fight.monsters)
            if (entry.alive()) ++profileLiving;
        ::d2d::timing::Tick profileTick(profileLog, tick, world.level->id,
            int(world.lead().character.stats.get(d2d::d2s::kLevel)), world.fight.monsters.size(), profileLiving);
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
        if path in PHASES:
            text = split_phases(text, *PHASES[path])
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
