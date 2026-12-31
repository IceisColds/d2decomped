// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include "stash_fixture.hpp"

#include <autopilot.hpp>
#include <level.hpp>
#include <protocol.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdio>
#include <exception>
#include <variant>

int main() try {
    using namespace d2d::autopilot;
    using namespace d2d::game;
    d2d::test::StashData fixture;
    Level remote;
    World world(&fixture.data, -1, -1);
    world.enter(d2d::test::character("One"));
    auto& member = world.join(d2d::test::character("Two"));
    world.lead().corpses.emplace_back().level = world.level;
    member.corpses.emplace_back().level = &remote;
    auto& local = member.corpses.emplace_back();
    local.level = world.level;
    local.x = float(member.player.x);
    local.y = float(member.player.y);
    world.act_as(member);
    TownMemory visit;
    Status status;
    Decision orders;
    const bool done = tick_town(visit, snapshot_from(world), status, orders);
    assert(!done && orders.commands.size() == 1);
    const auto* picked = std::get_if<cmd::Interact>(&orders.commands.front());
    assert(picked && picked->npc == -3001 && world.actor == &member);
    assert(world.lead().corpses.size() == 1 && member.corpses.size() == 2);
} catch (const std::exception& error) {
    std::fprintf(stderr, "member town: %s\n", error.what());
    return 1;
}
