// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// The frame's crowd points into the monsters and the pets (Fight::crowd); a
// birth or a raised pet can move their list mid-frame. CrowdTrack (d2d's own:
// game.exe's grid stamps each unit in place) points it at the same units again,
// found by id: the moved monsters where they are now, one gone dropped, a
// player as it was. In Act 5 the merc's walk read a freed monster's stamp.

#include <ai/crowd_track.hpp>
#include <ai/units.hpp>

#include <cassert>
#include <cstdio>
#include <exception>
#include <utility>
#include <vector>

using namespace d2d::game;

int main() try {
    UnitState player;
    std::vector<Monster> monsters(3);
    monsters.shrink_to_fit();
    for (std::size_t index = 0; index < monsters.size(); ++index) monsters[index].id = 100 + int(index);
    Crowd crowd;
    crowd.units.push_back(&player);
    for (const auto& monster : monsters) {
        crowd.units.push_back(&monster.unit);
        crowd.held.emplace_back(&monster.landing_mark, &monster.leaping);
    }
    CrowdTrack track;
    track.note(crowd, [&](const UnitState* unit) {
        for (const auto& monster : monsters) if (&monster.unit == unit || &monster.landing_mark == unit) return monster.id;
        return -1;
    });

    const Monster* const was = monsters.data();
    monsters.erase(monsters.begin() + 1);                       // 101 is gone
    monsters.emplace_back().id = 200;                           // a birth: the list moves
    monsters.resize(64);
    assert(monsters.data() != was);
    const auto find = [&](int id) -> const Monster* {
        for (const auto& monster : monsters) if (monster.id == id) return &monster;
        return nullptr;
    };
    const Crowd fresh = track.again(crowd, [&](int id) -> const UnitState* {
        const Monster* monster = find(id);
        return monster ? &monster->unit : nullptr;
    }, [&](int id) -> std::pair<const UnitState*, const bool*> {
        const Monster* monster = find(id);
        if (!monster) return { nullptr, nullptr };
        return { &monster->landing_mark, &monster->leaping };
    });
    std::printf("units %zu (player, 100, 102), held %zu\n", fresh.units.size(), fresh.held.size());
    assert(fresh.units.size() == 3 && fresh.units[0] == &player);
    assert(fresh.units[1] == &find(100)->unit && fresh.units[2] == &find(102)->unit);
    assert(fresh.held.size() == 2 && fresh.held[0].first == &find(100)->landing_mark && fresh.held[1].second == &find(102)->leaping);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_crowd_track: %s\n", error.what());
    return 1;
}
