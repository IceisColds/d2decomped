// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include "stash_fixture.hpp"

#include <autopilot.hpp>
#include <d2s.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdio>
#include <exception>

int main() try {
    using namespace d2d::autopilot;
    using namespace d2d::game;
    d2d::test::StashData fixture;
    Level field;
    field.id = d2d::rules::level_ids::kBloodMoor;
    World world(&fixture.data, -1, -1);
    world.enter(d2d::test::character("One"));
    auto& leader = world.lead();
    auto& other = world.join(d2d::test::character("Two"));
    other.character.stats.values[d2d::d2s::kLevel] = 19;
    other.character.stats.values[d2d::d2s::kLife] = 10 * 256;
    world.act_as(leader);
    Brain first, second;
    first.set_enabled(true);
    second.set_enabled(true);
    const auto initial = first.tick_for(world, leader.id, Driver::independent);
    const auto local = second.tick_for(world, other.id, Driver::independent);
    assert(initial && local && initial->status.character_level == 1 && local->status.character_level == 19);
    assert(leader.autopiloted && other.autopiloted && world.actor == &leader && world.fight.actor == &leader);
    second.set_paused(true);
    const auto paused = second.tick_for(world, other.id, Driver::independent);
    assert(paused && paused->commands.empty() && leader.autopiloted && !other.autopiloted);
    second.set_paused(false);
    world.split_levels = true;
    const auto* town = world.level;
    leader.on_level = town;
    other.on_level = &field;
    const auto wrong_turn = second.tick_for(world, other.id, Driver::independent);
    const auto missing = second.tick_for(world, -1, Driver::independent);
    assert(!wrong_turn && !missing && !other.autopiloted && world.actor == &leader && world.level == town);
    world.swap_to(&field);
    const auto away = second.tick_for(world, other.id, Driver::independent);
    assert(away && away->status.phase != Phase::town && away->action == ClientAction::none && other.autopiloted);
    assert(world.actor == &leader && world.fight.actor == &leader && world.level == &field);
    const auto forbidden = second.tick_for(world, other.id, Driver::party);
    assert(!forbidden);
    world.swap_to(town);
    other.on_level = town;
    const auto home = second.tick_for(world, other.id, Driver::independent);
    assert(home && home->status.phase == Phase::town && world.actor == &leader);
} catch (const std::exception& error) {
    std::fprintf(stderr, "bound brain: %s\n", error.what());
    return 1;
}
