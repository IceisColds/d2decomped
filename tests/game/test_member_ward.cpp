// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include "stash_fixture.hpp"

#include <autopilot.hpp>
#include <gear.hpp>
#include <protocol.hpp>
#include <quests.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdio>
#include <exception>
#include <variant>

int main() try {
    using namespace d2d::autopilot;
    using namespace d2d::game;
    d2d::test::StashData fixture;
    World world(&fixture.data, -1, -1);
    world.enter(d2d::test::character("One"));
    auto& member = world.join(d2d::test::character("Two"));
    member.offline_follower = true;
    auto& antidote = member.character.items.emplace_back(d2d::test::bag_item("yps"));
    antidote.id = 91;
    d2d::rules::quest::set(world.quests(), d2d::rules::AndyQuest::kQuest, 0);
    world.act_as(member);
    const auto leftover = [&] {
        Snapshot snap;
        snap.world = &world;
        snap.in_town = false;
        Decision decision;
        drink_ward(snap, decision);
        if (decision.commands.empty()) return false;
        const auto* used = std::get_if<cmd::UseItem>(&decision.commands.front());
        return decision.commands.size() == 1 && used && used->item == 91;
    };
    assert(leftover());
    world.split_levels = true;
    assert(!leftover());
    d2d::rules::quest::set(world.quests(), d2d::rules::AndyQuest::kQuest, 0);
    assert(leftover());
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
