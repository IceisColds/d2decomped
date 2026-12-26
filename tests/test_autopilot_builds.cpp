// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <autopilot.hpp>
#include <d2s.hpp>

#include <cassert>
#include <cstdio>
#include <exception>

int main() try {
    using namespace d2d::autopilot;
    Snapshot snap;
    snap.character_class = d2d::d2s::kPaladin;
    snap.level = 8;
    snap.stat_points = 5;
    snap.skill_points = 1;
    snap.strength = 25;
    snap.dexterity = 20;
    snap.vitality = 25;
    snap.energy = 15;
    assert(next_stat(snap) == 0);   // strength floor first
    snap.strength = 80;
    snap.dexterity = 80;
    assert(next_stat(snap) == 3);   // then vitality
    const auto leveling = skill_plan(d2d::d2s::kPaladin, false);
    const auto endgame = skill_plan(d2d::d2s::kSorceress, true);
    assert(!leveling.empty() && leveling.front().name == "Might");
    assert(!endgame.empty() && endgame.front().name == "Frozen Orb");
    assert(next_skill_index(snap, false) == -1);
    snap.skill_points = 0;
    assert(next_skill_index(snap, false) == -1);
    snap.character_class = d2d::d2s::kSorceress;
    snap.level = 2;
    snap.strength = 10;
    snap.energy = 35;
    assert(next_stat(snap) == 1);
    // A Necromancer of level 9 with the strength for leather armour: life before more of it.
    snap.character_class = d2d::d2s::kNecromancer;
    snap.level = 9;
    snap.strength = 24;
    snap.energy = 44;
    snap.vitality = 15;
    assert(next_stat(snap) == 3);
    // A Druid's points go to life too, an Assassin's to mana for her traps first.
    snap.character_class = d2d::d2s::kDruid;
    snap.dexterity = 20;
    snap.energy = 20;
    assert(next_stat(snap) == 3);
    snap.character_class = d2d::d2s::kAssassin;
    assert(next_stat(snap) == 1);
    snap.energy = 44;
    assert(next_stat(snap) == 3);
    for (int cls = 0; cls < 7; ++cls) {
        assert(!skill_plan(cls, false).empty());
        assert(!skill_plan(cls, true).empty());
    }
    std::printf("autopilot builds: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_builds: %s\n", error.what());
    return 1;
}
