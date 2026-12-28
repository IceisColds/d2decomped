# SPDX-License-Identifier: GPL-3.0-or-later
"""Add passive observers to private copies of the game and equality harnesses."""
import importlib
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "equality"))
equality = importlib.import_module("generate")
NS = "::d2d::test::hits::"


def replace(text, anchor, replacement):
    if text.count(anchor) != 1:
        raise ValueError(f"Expected a single hit hook at {anchor!r}")
    return text.replace(anchor, replacement)


def game_source(path, text):
    def before(anchor, code):
        nonlocal text
        text = replace(text, anchor, code + "\n        " + anchor)

    def after(anchor, code):
        nonlocal text
        text = replace(text, anchor, anchor + "\n        " + code)

    if path == "fight/tick.cpp":
        # Read finalized post-absorb records before retaliation can kill a striker.
        after("foe.damage = absorb(foe, now_ms);", NS + "blows(*this, *actor, foe);")
        before("if (foe.crush_fine > 0 && !dead()) {", f"const auto hitStart = {NS}life(*actor);")
        before("if (!foe.blows.empty() && !dead()) {",
               f'{NS}loss(*this, *actor, hitStart, "crush", 0);')
        before("if ((foe.damage > 0 || fine > 0) && !dead()) {",
               f"const auto hitBefore = {NS}life(*actor);")
        before("for (const int divisor : foe.crushed) {",
               f'{NS}loss(*this, *actor, hitBefore, "loss", 7);')
        after("const std::int64_t crush = crushing_blow(life, divisor, foe.pick.damage_resist);",
              "    const auto crushBefore = life;")
        after("life = std::max<std::int64_t>(life - crush, 0);",
              f'    {NS}loss(*this, *actor, crushBefore, "crush", 0);')
    elif path == "fight/setup.cpp":
        before("double life = 0, mana = 0;", "bool hitPoison = false;")
        after("life += regen_entry.life * duration; mana += regen_entry.mana * duration;",
              "    if (regen_entry.poison && duration > 0) hitPoison = true;")
        before("if (life_gain < 0) life_stat", "const auto regenBefore = life_stat;")
        after("else life_stat = std::max(life_stat, std::min(actor->character.stats.values[kMaxLife], life_stat + life_gain));",
              f'{NS}loss(*this, *actor, regenBefore, "regen", hitPoison ? 5 : 7);')
    else:
        sites = {
            "world/objects.cpp": [
                ("if (kind != 0) take_fire_blast(life,", "actor->struck_by = { 2, object.object_id };", "*actor", "kind != 0 ? 2 : 0"),
                ("take_blast(player.character.stats.values[kLife],", "player.struck_by = { 2, barrel.object_id };", "player", "0")],
            "world/clickables.cpp": [
                ("take_fire_blast(life, player->character.stats.values", "player->struck_by = { 2, soul.object_id,", "*player", "2"),
                ("take_blast(life, d2d::rules::blast_taken", "player->struck_by = { 2, spikes.object_id,", "*player", "0")]}
        for start, end, hero, field in sites[path]:
            before(start, f"const auto blastBefore = {NS}life({hero});")
            before(end, f'{NS}loss(fight, {hero}, blastBefore, "object", {field});')
    return '#include "hit_log.hpp"\n' + text


def generate(root, output):
    equality.main(root, output)
    for path in ("fight/tick.cpp", "fight/setup.cpp", "world/objects.cpp", "world/clickables.cpp"):
        source = (root / "components/game" / path).read_text(encoding="utf-8")
        target = output / "game" / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(game_source(path, source), encoding="utf-8")
    for source in output.glob("verify_*.cpp"):
        text = source.read_text(encoding="utf-8")
        text = equality.insert(text, r"^ +d2d::test::equality::Trace equalityTrace;", NS + "Log hitLog;")
        text = equality.insert(text, r"^ +equalityTrace.record\(world, tick, decision\);",
                               "hitLog.leave(world.fight, world.lead(), decision.status.objective, tick);", before=True)
        text = equality.insert(text, r"^ +world\.tick\(orders,.*", "{ " + NS + "Scope hitScope(hitLog, tick);", before=True)
        text = equality.insert(text, r"^ +world\.tick\(orders,.*", "}")
        text = equality.insert(text, r"^ +equalityTrace.finish\(\);", "hitLog.output.close();", before=True)
        source.write_text('#include "hit_log.hpp"\n' + text, encoding="utf-8")


if __name__ == "__main__":
    generate(Path(sys.argv[1]), Path(sys.argv[2]))
