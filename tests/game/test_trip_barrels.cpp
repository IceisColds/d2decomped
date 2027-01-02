// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A hero with no way on breaks the barrels about (Brain::break_way). Shut in by a ring of them on a cellar of the
// Forgotten Tower, one on a trip to the Countess gets out. Without that the trip ended there: "route blocked".
#include <character.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <independent_party.hpp>
#include <level.hpp>
#include <level_builder.hpp>
#include <level_ids.hpp>
#include <object_ids.hpp>
#include <protocol.hpp>
#include <world.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <stdexcept>
#include <utility>

int main() try {
    using namespace d2d::game;
    namespace ids = d2d::rules::level_ids;
    const auto* root = std::getenv("D2_MPQ_DIR");
    if (!root || !std::filesystem::exists(std::filesystem::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const auto* patch = std::getenv("D2_PATCH_INSTALLER");
    auto data = load_game_data(root, patch ? std::filesystem::path(patch) : std::filesystem::path{}, 4660);
    if (!data) throw std::runtime_error("data");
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
        hero.stats.values[d2d::d2s::kLevel] = 30;
        for (std::size_t index = 0; index < 9; ++index) hero.header.waypoints[0].at(index >> 3) |= std::uint8_t(1 << (index & 7));
        hero.stats.values[d2d::d2s::kMaxLife] = hero.stats.values[d2d::d2s::kLife] = 400 * 256;
        hero.panel = panel_stats(*data, hero.header, hero.items, hero.stats);
        return hero;
    };
    World world(&*data, -1, -1);
    world.enter(create("Home"));
    auto& runner = world.join(create("Runner"));
    runner.offline_follower = true;
    d2d::autopilot::IndependentParty party;
    if (!party.start_countess(world, runner.id)) throw std::runtime_error("not sent");
    std::uint32_t now = 1000;
    const auto no_monsters = [&] { if (world.level->id == ids::kTowerCellarLevel5 - 2) world.fight.monsters.clear(); };     // the barrels are the whole of it
    const auto tick = [&] {
        party.prepare(world, true, false, {});
        world.turn_done = no_monsters;
        party.tick(world, {}, now + kTickMs, now, false);
        now += kTickMs;
    };
    using Stage = d2d::autopilot::CountessTrip::Stage;
    for (int count = 0; count < 3000 && party.trip().stage == Stage::prepare; ++count) tick();
    if (party.trip().stage != Stage::tower) throw std::runtime_error("not ready: " + party.trip().reason);

    auto* cellar = const_cast<Level*>(data->level(ids::kTowerCellarLevel5 - 2));
    if (!cellar) throw std::runtime_error("no cellar");
    const auto door = std::ranges::find(cellar->warps, ids::kTowerCellarLevel5 - 3, &LevelWarp::destination);
    if (door == cellar->warps.end()) throw std::runtime_error("no way in");
    const auto landing = World::warp_arrival(*cellar, float(door->unit_x), float(door->unit_y));
    if (!landing) throw std::runtime_error("no room at the way in");
    const auto [centre_x, centre_y] = *landing;
    d2d::rules::Rng rolls(3);
    auto made = object_npc(*data, data->builder->objects, data->builder->obj_row, cellar->id, 7, 0, 0, rolls);   // Objects.txt 7: the barrel
    if (!made || made->operate_fn != d2d::rules::operate_fn::kBarrel) throw std::runtime_error("not a barrel");
    auto& copy = *made;
    copy.preoperated = false;
    constexpr int kSide = 6;                                     // subtiles from him; a barrel is one wide
    for (int column = -kSide; column <= kSide; ++column)
        for (int row = -kSide; row <= kSide; ++row) {
            if (std::max(std::abs(column), std::abs(row)) != kSide) continue;
            copy.x = float(centre_x) + float(column) * 0.2f;
            copy.y = float(centre_y) + float(row) * 0.2f;
            cellar->npcs.push_back(copy);
            set_footprint(*cellar, copy, true);
        }
    world.act_as(runner);
    world.go_alone(cellar, centre_x, centre_y, "test");
    world.act_as(world.lead());
    float furthest = 0;
    for (int count = 0; count < 1500 && !party.trip().finished() && runner.on_level == cellar && furthest < 3.f; ++count) {
        runner.character.stats.values[d2d::d2s::kLife] = runner.character.stats.values[d2d::d2s::kMaxLife];
        tick();
        furthest = std::max(furthest, std::hypot(runner.player.x - float(centre_x), runner.player.y - float(centre_y)));
        if (party.trip().stage != Stage::tower) throw std::runtime_error("gave up: " + party.trip().reason);
    }
    std::printf("%.1f cells from the ring's middle\n", double(furthest));
    if (furthest < 3.f && runner.on_level == cellar) throw std::runtime_error("still shut in");
    std::puts("OK: a hero shut in by barrels breaks its way out");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_trip_barrels: %s\n", error.what());
    return 1;
}
