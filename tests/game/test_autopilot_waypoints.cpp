// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A waypoint the autopilot can't get to costs it that one, not every other till the next new game: a Necromancer alone
// fled Andariel to a new game, and walked the ten levels back from the Black Marsh. And one far off the way on isn't
// gone to at all when the next level has its own: the Great Marsh's on some maps.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <object_ids.hpp>
#include <protocol.hpp>
#include <route.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;
namespace ids = d2d::rules::level_ids;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kBarbarian, "Hero", false, true, rng);
    Character character;
    character.name = "Hero";
    character.character_class = d2d::d2s::kBarbarian;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = true;
    character.expansion = true;
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    auto& hero = world.lead();
    auto& stats = hero.character.stats.values;
    stats[d2d::d2s::kLevel] = 40;
    stats[d2d::d2s::kMaxLife] = stats[d2d::d2s::kLife] = 500 << 8;

    d2d::autopilot::Brain brain;
    brain.set_enabled(true);
    std::uint32_t now = 60 * kTickMs;
    // Walks on from the level's middle, nobody about, till its waypoint is lit or `most` ticks are over.
    const auto lights = [&](int level, bool walled, int most) {
        auto& ground = const_cast<Level&>(*data->level(level));
        const auto lamp = d2d::autopilot::placed_operate(*data, ground, d2d::rules::operate_fn::kWaypoint, 0.f, 0.f);
        assert(lamp);
        const auto [spot_x, spot_y] = ground.nearest_free(lamp->first + 9.f, lamp->second);
        world.arrive(&ground, spot_x, spot_y, "the level");
        const int wide = ground.ds1.width() * 5, high = ground.ds1.height() * 5;
        for (int tick = 0; tick < most && world.level == &ground && !d2d::autopilot::waypoint_lit(world, level); ++tick, now += kTickMs) {
            world.fight.monsters.clear();
            if (walled)
                for (int row = 0; row < high; ++row)
                    for (int column = 0; column < wide; ++column) {
                        const float off = std::hypot(float(column) / 5.f - lamp->first, float(row) / 5.f - lamp->second);
                        if (off > 3.f && off < 4.f) ground.walk[std::size_t(row * wide + column)] = 0xffff;
                    }
            auto decision = brain.tick(d2d::autopilot::snapshot_from(world));
            std::vector<Order> orders;
            for (auto& command : decision.commands) orders.push_back({ hero.id, std::move(command) });
            world.tick(orders, now + kTickMs, now);
        }
        return d2d::autopilot::waypoint_lit(world, level);
    };
    const bool shut = lights(ids::kColdPlains, true, 1500), open = lights(ids::kStonyField, false, 1500);
    std::printf("lit: the one walled off %d, the next %d\n", int(shut), int(open));
    std::fflush(stdout);
    assert(!shut && open);

    // Map 1's Great Marsh: 223 cells to the waypoint and 108 back to the way out, 138 off. Map 6's lies near the way.
    // The Ancients' Way's is the last before the Ancients: gone to whatever it costs.
    constexpr int kGreatMarsh = 77, kFarOasis = 43;
    struct Way { std::uint32_t map; int level, target; float in_x, in_y; bool passed; };
    for (const auto& way : { Way{ 1, kGreatMarsh, ids::kFlayerJungle, 63.f, 182.f, true }, Way{ 6, kGreatMarsh, ids::kFlayerJungle, 20.f, 191.f, false },
                             Way{ 2, ids::kAncientsWay, ids::kArreatSummit, 20.f, 20.f, false } }) {
        set_map_seed(*data, way.map, 0);
        World lands(&*data, -1, -1);
        lands.enter(hero.character);
        const auto& ground = *data->level(way.level);
        d2d::autopilot::LevelGraph graph;
        graph.refresh(*data);
        const auto [in_x, in_y] = ground.nearest_free(way.in_x, way.in_y);
        lands.arrive(&ground, in_x, in_y, "the level before");
        const bool passed = d2d::autopilot::waypoint_out_of_the_way(lands, graph, way.target);
        std::printf("map %u level %d: its waypoint passed by %d\n", way.map, way.level, int(passed));
        std::fflush(stdout);
        assert(passed == way.passed);
    }

    // To the Ancient Tunnels he goes through the Lost City, from its own waypoint or the Far Oasis's; to a level with its
    // waypoint lit through none.
    const auto way = [&](int target) {
        d2d::autopilot::LevelGraph graph;
        graph.refresh(*data);
        return d2d::autopilot::way_to(world, graph, target);
    };
    world.set_waypoint(waypoint_index(*data, kFarOasis));
    assert((way(ids::kAncientTunnels) == std::vector{ kFarOasis, int(ids::kLostCity) }));
    world.set_waypoint(waypoint_index(*data, ids::kLostCity));
    assert((way(ids::kAncientTunnels) == std::vector{ int(ids::kLostCity) }));
    assert(way(ids::kLostCity).empty());
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_waypoints: %s\n", error.what());
    return 1;
}
