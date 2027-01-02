// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// A kill's drop asks who stands where as it lands. The frame's crowd points into the monsters' and the pets' lists,
// and a sentry thrown since it was gathered had moved one: the drop read freed units, and the game crashed two hours
// into an Assassin's fight with the High Council.

#include <ai.hpp>
#include <ai/units.hpp>
#include <character_store.hpp>
#include <fight.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <utility>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto made = new_character(*data, d2d::d2s::kAssassin, "Vex", true, true, rng);
    Character character;
    character.name = "Vex";
    character.character_class = d2d::d2s::kAssassin;
    character.header = std::move(made.header);
    character.stats = made.stats;
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    const auto* moor = data->level(d2d::rules::level_ids::kBloodMoor);
    assert(moor);
    world.arrive(moor, moor->start.first, moor->start.second, "the test");
    world.act_as(world.lead());
    world.loot.enter(moor);
    auto& fight = world.fight;
    // Open floor, not the edge she comes in by.
    const auto [at_x, at_y] = moor->nearest_free(float(moor->ds1.width()) / 2, float(moor->ds1.height()) / 2);
    const bool floor_there = world.loot.find_landing(at_x, at_y).has_value();
    assert(floor_there);

    // The crowd gathered first holds a unit whose list is gone by the kill, the live one a unit out of the way.
    Crowd live;
    int asked = 0;
    fight.live_crowd = [&]() -> const Crowd& { ++asked; return live; };
    int dropped = 0;
    constexpr std::uint32_t now = 100000;
    for (int kill = 0; kill < 40; ++kill) {
        auto gone = std::make_unique<UnitState>();
        Crowd stale;
        stale.units.push_back(gone.get());
        gone.reset();
        fight.monsters.clear();
        fight.monsters.push_back(make_monster(*data, data->monsters.row("zombie1"), at_x, at_y, rng, 0));
        fight.monsters.back().seed = d2d::rules::Rng(1000u + unsigned(kill) * 7919u);
        world.loot.standing = &stale;
        const auto before = world.loot.ground.size();
        const int asked_before = asked;
        fight.killed(0, now, true, Fight::KillRecord::other);
        assert(asked > asked_before && world.loot.standing == &live);
        dropped += int(world.loot.ground.size() > before);
        world.loot.standing = nullptr;
    }
    std::printf("%d of 40 dropped something\n", dropped);
    std::fflush(stdout);
    assert(dropped > 5);

    // Nobody is counted where nobody was: an unset one stays so.
    fight.follow_crowd();
    assert(!world.loot.standing && !fight.frame_crowd);

    // The tick leaves none of it behind.
    world.tick({}, now + 40, now);
    assert(!fight.live_crowd && !world.loot.standing && !fight.frame_crowd);
    std::puts("OK: a drop asks who stands there now");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_drop_crowd: %s\n", error.what());
    return 1;
}
