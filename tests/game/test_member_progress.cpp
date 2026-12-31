// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include "stash_fixture.hpp"

#include <autopilot.hpp>
#include <errands.hpp>
#include <level_ids.hpp>
#include <quests.hpp>
#include <quests_act5.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdio>
#include <exception>

int main() try {
    using namespace d2d::autopilot;
    namespace rules = d2d::rules;
    d2d::test::StashData fixture;
    d2d::game::World world(&fixture.data, -1, -1);
    world.enter(d2d::test::character("One", { d2d::test::bag_item("box") }));
    auto& partner = world.join(d2d::test::character("Two"));
    auto& leader = world.lead();
    rules::quest::set(leader.character.header.quests[0], rules::EveQuest::kQuest, 0);
    rules::quest::set(leader.character.header.quests[0], rules::RiteQuest::kQuest, 0);
    const auto before = partner.character.header.quests;
    const auto skip = [](const Errand&) { return false; };
    constexpr int keep = rules::level_ids::kWorldstoneKeepLevel1;
    world.act_as(leader);
    assert(carries(world, "box") && !keep_shut(world, keep));
    const auto finished = next_errand(world, skip);
    assert(finished.kind == Errand::Kind::next_difficulty);
    world.act_as(partner);
    assert(!carries(world, "box") && keep_shut(world, keep));
    const auto fresh = next_errand(world, skip);
    assert(fresh.kind != Errand::Kind::next_difficulty && fresh.kind != Errand::Kind::finished);
    partner.held = d2d::test::bag_item("msf");
    assert(carries(world, "msf"));
    world.act_as(leader);
    assert(!carries(world, "msf"));
    Brain brain;
    brain.set_enabled(true);
    const auto local = brain.tick_for(world, partner.id, Driver::independent);
    assert(local && local->action == ClientAction::none && local->commands.empty());
    assert(partner.character.header.quests == before && world.actor == &leader);
} catch (const std::exception& error) {
    std::fprintf(stderr, "member progress: %s\n", error.what());
    return 1;
}
