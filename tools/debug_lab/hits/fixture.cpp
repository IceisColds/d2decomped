// SPDX-License-Identifier: GPL-3.0-or-later
// Compare the same synthetic fight with recording disabled and enabled.
#include "hit_log.hpp"

#include <cues.hpp>
#include <loot.hpp>
#include <state.hpp>

#include <array>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <memory>
#include <vector>

namespace {
using namespace d2d;

auto sample(test::hits::Log* log) {
    auto data = std::make_unique<game::GameData>();
    const game::Level* level = &data->town;
    data->town.id = 111;
    rules::Rng random{4321};
    game::Cues cues{};
    game::Loot loot{data.get(), level, random, cues};
    game::Fight fight{data.get(), level, random, loot, cues};
    auto hero = std::make_unique<game::Fight::Hero>();
    hero->character.name = "Vex";
    hero->id = 1;
    auto& stats = hero->character.stats.values;
    stats[d2s::kMaxLife] = stats[d2s::kLife] = 400 * 256;
    fight.monsters.resize(3);
    for (int index = 0; index < 3; ++index) {
        auto& monster = fight.monsters[std::size_t(index)];
        monster.type = 10;
        monster.id = index + 5;
        monster.hit_points = 100;
        monster.killable = true;
        monster.align = index == 2 ? 2 : 0;
        monster.unit.x = index == 1 ? 6.f : 1.5f;
        monster.boss = rules::Boss::minion;
        monster.boss_res[2] = 110;
        monster.res_cut[2] = -10;
    }
    std::vector<std::array<std::uint64_t, 4>> results;
    for (int tick = 0; tick < 20; ++tick) {
        game::Foe foe{};
        foe.fighter.res[0] = 75;
        auto& blow = foe.blows.emplace_back();
        blow.striker = 5;
        blow.damage = foe.damage = 3 + random(4);
        blow.physical = blow.damage - 2;
        blow.parts[0].fine = 512;
        const auto initial = stats[d2s::kLife];
        const auto apply = [&] {
            if (log) test::hits::blows(fight, *hero, foe);
            stats[d2s::kLife] -= foe.damage * 256;
            if (log) test::hits::loss(fight, *hero, initial, "loss", 7);
        };
        if (log) {
            test::hits::Scope observing(*log, tick);
            apply();
        } else {
            apply();
        }
        test::equality::Frame frame;
        frame.players.list("stats", stats);
        frame.movement(frame.players, hero->player, hero->id, level);
        frame.random.seed("hero", hero->seed);
        frame.random.seed("world", random);
        for (const auto& monster : fight.monsters) frame.monster(frame.monsters, monster, level);
        results.push_back({frame.players.value, frame.monsters.value, frame.random.value, random.next()});
    }
    if (log) log->leave(fight, *hero, "Chicken", 20);
    return results;
}
} // namespace

int main() try {
    const auto baseline = sample(nullptr);
    d2d::test::hits::Log log;
    const auto observed = sample(&log);
    log.output.close();
    if (baseline != observed) return 1;
    std::puts("20 ticks agree on heroes, monsters, RNG states and next draws");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 2;
}
