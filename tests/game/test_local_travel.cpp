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
    assert(world.shared_screen());
    world.split_levels = true;
    assert(!world.shared_screen() && !member.own_screen);
    world.now = 50000;
    const auto take = [&](int destination) {
        world.tick({}, world.now + kTickMs, world.now);
        assert(world.actor == &leader && world.level == town);
        world.swap_to(member.on_level);
        world.act_as(member);
        const auto& units = world.level->npcs;
        const auto stone = std::ranges::find(units, d2d::rules::operate_fn::kWaypoint, &Npc::operate_fn);
        assert(stone != units.end());
        world.set_waypoint(waypoint_index(*data, destination));
        world.apply(cmd::Waypoint{ int(stone - units.begin()), destination }, world.now);
        assert(member.on_level->id == destination && leader.on_level == town);
    };
    take(ids::kLutGholein);
    take(ids::kRogueEncampment);
    take(ids::kColdPlains);
    world.swap_to(member.on_level);
    world.act_as(member);
    world.open_portal(world.now);
    const auto pair = member.portal_pair;
    assert(world.portal.at(pair).level == member.on_level);
    member.player.x = world.portal.at(pair).x;
    member.player.y = world.portal.at(pair).y;
    member.take_portal = int(pair);
    world.use_portal(world.now + 5000);
    assert(member.on_level == town && leader.on_level == town);
    take(ids::kColdPlains);
    world.swap_to(member.on_level);
    world.act_as(member);
    member.pmode = kModeDD;
    member.character.stats.values[d2d::d2s::kLife] = 0;
    world.respawn(world.now + 10000);
    assert(member.on_level == town && leader.on_level == town && member.character.stats.get(d2d::d2s::kLife) > 0);
    world.tick({}, 61040, 61000);
    assert(world.actor == &leader && world.level == town && !world.turn_done);
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
