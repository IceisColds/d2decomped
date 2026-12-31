// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include "stash_fixture.hpp"

#include <autopilot.hpp>
#include <d2s.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <exception>
#include <variant>

int main() try {
    using namespace d2d::autopilot;
    using namespace d2d::game;
    namespace save = d2d::d2s;
    d2d::test::StashData fixture;
    Level field;
    field.id = d2d::rules::level_ids::kBloodMoor;
    World world(&fixture.data, -1, -1);
    world.enter(d2d::test::character("One"));
    auto& member = world.join(d2d::test::character("Two"));
    const auto* town = world.level;
    world.split_levels = true;
    world.lead().on_level = town;
    member.on_level = &field;
    world.swap_to(&field);
    world.act_as(world.lead());
    member.pmode = -1;
    member.character.stats.values[save::kLife] = 10 * 256;
    member.character.stats.values[save::kMaxLife] = 100 * 256;
    auto& items = member.character.items;
    items.push_back(d2d::test::bag_item("hp1"));
    items.back().id = 101;
    items.push_back(d2d::test::bag_item("tsc", 1));
    items.back().id = 102;
    world.act_as(member);
    assert(has_portal(world));
    world.act_as(world.lead());
    assert(!has_portal(world));
    Brain brain;
    brain.set_enabled(true);
    const auto emergency = brain.tick_for(world, member.id, Driver::independent);
    assert(emergency && emergency->action == ClientAction::none);
    const auto used = [&](int wanted) {
        return std::ranges::any_of(emergency->commands, [&](const Command& command) {
            const auto* use = std::get_if<cmd::UseItem>(&command);
            return use && use->item == wanted;
        });
    };
    assert(used(101) && used(102));
    member.character.stats.values[save::kLife] = 100 * 256;
    const auto pair = member.portal_pair;
    world.portal.at(pair).level = &field;
    world.portal.at(pair + 1).level = town;
    const auto escape = brain.tick_for(world, member.id, Driver::independent);
    assert(escape && escape->action == ClientAction::none && escape->commands.size() == 1);
    const auto* entry = std::get_if<cmd::Interact>(&escape->commands.front());
    assert(entry && entry->npc == -2000 - int(pair));
    world.swap_to(town);
    member.on_level = town;
    const auto home = brain.tick_for(world, member.id, Driver::independent);
    assert(home && home->commands.empty() && home->status.phase == Phase::town && world.actor == &world.lead());
} catch (const std::exception& error) {
    std::fprintf(stderr, "member safety: %s\n", error.what());
    return 1;
}
