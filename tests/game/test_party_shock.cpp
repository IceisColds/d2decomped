// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A Paladin's aura in a fight is Resist Lightning while what strikes with lightning is near: a Lightning Enchanted
// boss, or one of the council. Else it stays Concentration.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <uniques.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kPaladin, "Guard", false, true, rng);
    Character guard;
    guard.name = "Guard";
    guard.character_class = d2d::d2s::kPaladin;
    guard.header = std::move(fresh.header);
    guard.stats = fresh.stats;
    guard.items = std::move(fresh.items);
    guard.panel = panel_stats(*data, guard.header, guard.items, guard.stats);
    guard.fresh = true;
    guard.expansion = true;
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(guard));
    auto& lead = world.lead();
    const auto learn = [&](const char* name) {
        const auto& ids = data->skills.class_ids[std::size_t(d2d::d2s::kPaladin)];
        const int skill = data->skills.by_name.at(name);
        lead.character.stats.skills[std::size_t(std::ranges::find(ids, skill) - ids.begin())] = 1;
        return skill;
    };
    static_cast<void>(learn("Blessed Hammer"));
    const int concentration = learn("Concentration");
    const Level* moor = data->level(d2d::rules::level_ids::kBloodMoor);
    assert(moor);
    const auto [spot_x, spot_y] = moor->nearest_free(float(moor->ds1.width()) / 2, float(moor->ds1.height()) / 2);
    world.arrive(moor, spot_x, spot_y, "the test");
    world.fight.monsters.clear();
    auto& boss = world.fight.monsters.emplace_back();
    boss.type = data->monsters.by_id.at("fallen1");
    boss.id = 1000;
    boss.boss = d2d::rules::Boss::unique;
    boss.mode = "NU";
    boss.stats.hit_points = boss.hit_points = 1000;
    boss.unit.x = lead.player.x + 5.f;
    boss.unit.y = lead.player.y;
    boss.mods.assign(1, d2d::rules::umod::lightning);
    assert(d2d::autopilot::aura_for(world, true) == concentration);         // not learned yet
    const int resist = learn("Resist Lightning");
    assert(d2d::autopilot::aura_for(world, true) == resist);
    assert(d2d::autopilot::aura_for(world, false) != resist);
    boss.unit.x = lead.player.x + 30.f;
    assert(d2d::autopilot::aura_for(world, true) == concentration);         // too far off
    boss.unit.x = lead.player.x + 5.f;
    boss.mods.assign(1, d2d::rules::umod::cold);
    assert(d2d::autopilot::aura_for(world, true) == concentration);
    boss.type = data->monsters.by_id.at("councilmember1");
    assert(d2d::autopilot::aura_for(world, true) == resist);
    boss.hit_points = 0;
    boss.mode = "DD";
    assert(d2d::autopilot::aura_for(world, true) == concentration);
    std::puts("OK: Resist Lightning where lightning strikes");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_shock: %s\n", error.what());
    return 1;
}
