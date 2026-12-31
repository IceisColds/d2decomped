// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include "stash_fixture.hpp"

#include <errands.hpp>
#include <level_ids.hpp>
#include <route.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdio>
#include <exception>

int main() try {
    using namespace d2d::autopilot;
    namespace ids = d2d::rules::level_ids;
    d2d::test::StashData fixture;
    fixture.data.waypoint_levels[1].push_back({ 9, ids::kLutGholein, "Town" });
    d2d::game::World world(&fixture.data, -1, -1);
    world.enter(d2d::test::character("One"));
    auto& partner = world.join(d2d::test::character("Two"));
    world.lead().character.header.waypoints[0][1] = 2;
    partner.character.header.waypoints[0][1] = 0;
    world.act_as(partner);
    partner.offline_follower = true;
    assert(waypoint_lit(world, ids::kLutGholein));
    partner.offline_follower = false;
    assert(!waypoint_lit(world, ids::kLutGholein) && story_act(world) == 0);
    world.split_levels = true;
    partner.character.header.waypoints[1][1] = 2;
    assert(!waypoint_lit(world, ids::kLutGholein));
    partner.character.header.difficulty = { 0, 0x80, 0 };
    assert(waypoint_lit(world, ids::kLutGholein) && story_act(world) == 1);
    world.act_as(world.lead());
    assert(waypoint_lit(world, ids::kLutGholein));
} catch (const std::exception& error) {
    std::fprintf(stderr, "member travel: %s\n", error.what());
    return 1;
}
