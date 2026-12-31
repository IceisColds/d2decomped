// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include "stash_fixture.hpp"

#include <autopilot.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <local_party.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdio>
#include <exception>

int main() try {
    using namespace d2d::autopilot;
    using namespace d2d::game;
    d2d::test::StashData fixture;
    Level remote;
    remote.id = d2d::rules::level_ids::kBloodMoor;
    World world(&fixture.data, -1, -1);
    world.enter(d2d::test::character("One"));
    auto& member = world.join(d2d::test::character("Two"));
    auto& leader = world.lead();
    leader.player.x = 3.f;
    member.player.x = 35.f;
    for (const float spot : { 4.f, 34.f }) {
        auto& enemy = world.fight.monsters.emplace_back();
        enemy.type = 7;
        enemy.hit_points = 256;
        enemy.align = 0;
        enemy.unit.x = spot;
    }
    world.act_as(leader);
    assert(quarry(world, 7) == 0);
    world.act_as(member);
    assert(quarry(world, 7) == 1);
    world.split_levels = true;
    leader.on_level = &remote;
    member.on_level = world.level;
    assert(fighting_alone(world));
    leader.ghost = true;
    assert(!rescue_here(world));
    leader.ghost = false;
    member.offline_follower = true;
    world.act_as(leader);
    world.swap_to(&remote);
    assert(!follower_here(world) && fighting_alone(world));
    member.on_level = &remote;
    assert(follower_here(world) && !fighting_alone(world));
    member.ghost = true;
    assert(rescue_here(world) && fighting_alone(world));
    world.split_levels = false;
    assert(rescue_here(world) && !fighting_alone(world));
} catch (const std::exception& error) {
    std::fprintf(stderr, "member combat: %s\n", error.what());
    return 1;
}
