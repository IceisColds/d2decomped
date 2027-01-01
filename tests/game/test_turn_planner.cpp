// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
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
    world.act_as(member);
    world.go_alone(field, field->start.first, field->start.second, "test");
    world.act_as(leader);
    leader.running = member.running = false;
    int planned = 0, published = 0;
    const std::vector<Order> keyboard{ Order{ leader.id, cmd::Run{ true } } };
    tick_planned(world, keyboard, 50040, 50000, [&](std::vector<Order>& orders) {
        assert(world.players.size() == 1 && world.actor == &world.lead());
        assert(world.level == world.actor->on_level && orders.empty());
        if (world.actor == &member) orders.push_back({ member.id, cmd::Run{ true } });
        ++planned;
    });
    assert(planned == 2 && member.running && leader.running);
    assert(world.level == town && world.actor == &leader && world.players.size() == 2);
    world.turn_done = [&] { ++published; };
    world.tick({}, 50080, 50040);
    assert(published == 2 && planned == 2 && world.actor == &leader);
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
