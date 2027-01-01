// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <autopilot.hpp>
#include <character.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <npc.hpp>
#include <object_ids.hpp>
#include <protocol.hpp>
#include <world.hpp>
#include <world/turn_planner.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>

int main() try {
    using namespace d2d::game;
    namespace ids = d2d::rules::level_ids;
    const auto* root = std::getenv("D2_MPQ_DIR");
    if (!root || !std::filesystem::exists(std::filesystem::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const auto* patch = std::getenv("D2_PATCH_INSTALLER");
    auto data = load_game_data(root, patch ? std::filesystem::path(patch) : std::filesystem::path{}, 4660);
    assert(data);
    d2d::rules::Rng random(7);
    const auto create = [&](const char* name) {
        auto fresh = new_character(*data, 1, name, false, true, random);
        Character hero;
        hero.name = name;
        hero.expansion = true;
        hero.character_class = 1;
        hero.header = std::move(fresh.header);
        hero.stats = std::move(fresh.stats);
        hero.items = std::move(fresh.items);
        hero.panel = panel_stats(*data, hero.header, hero.items, hero.stats);
        return hero;
    };
    World world(&*data, -1, -1);
    world.enter(create("One"));
    auto& member = world.join(create("Two"));
    member.offline_follower = true;
    const auto* town = world.level;
    auto& leader = world.lead();
    leader.on_level = member.on_level = town;
    const auto* field = data->level(ids::kBloodMoor);
    assert(field);
    world.split_levels = true;
    auto& escort = world.join(create("Three"));
    escort.offline_follower = true;
    escort.on_level = town;
    world.runner_id = member.id;
    assert(world.shared_screen());
    world.act_as(member);
    assert(!world.shared_screen());
    world.go_alone(field, field->start.first, field->start.second, "test");
    assert(member.on_level == field && leader.on_level == town && escort.on_level == town);
    world.act_as(leader);
    const auto* next = data->level(ids::kColdPlains);
    assert(next);
    world.go_alone(next, next->start.first, next->start.second, "test");
    assert(member.on_level == field && leader.on_level == next && escort.on_level == next);
    world.tick({}, 50040, 50000);
    assert(world.actor == &leader && world.level == next);
    assert(world.shared_screen() && !world.here(member));
    escort.player.x = leader.player.x + 45;
    escort.pmode = -1;
    d2d::autopilot::Brain helper;
    std::vector<Order> orders;
    helper.assist(world, escort, orders);
    assert(escort.player.x < leader.player.x + 10 || !orders.empty());
    assert(world.actor == &leader);
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
