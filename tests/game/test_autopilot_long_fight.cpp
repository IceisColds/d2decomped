// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A fight that goes nowhere is left: Lyra, out of mana, threw Fire Bolts at the Urdars across the lava of the River
// of Flame for half an hour, and Nox his Teeth at a champion whose wounds closed as fast, till a new game. One that's
// falling, if slowly, is fought on. A pack behind a wall, seen from one spot of the way and gone the next, is left whole:
// one by one they were back before the last was left, and she walked to and fro there till a new game. Needs the game's MPQs (D2_MPQ_DIR) and the 1.14d patch (D2_PATCH_INSTALLER).

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
#include <fighter.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <walker.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <vector>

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
    auto fresh = new_character(*data, d2d::d2s::kSorceress, "Lyra", false, true, rng);
    Character character;
    character.name = "Lyra";
    character.character_class = d2d::d2s::kSorceress;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    character.expansion = true;
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    auto& lyra = world.lead();
    auto& open = const_cast<Level&>(*data->level(d2d::rules::level_ids::kBloodMoor));
    world.level = &open;
    world.fight.enter(&open);
    lyra.player.x = lyra.target_x = lyra.player.goal_x = 40.f;
    lyra.player.y = lyra.target_y = lyra.player.goal_y = 41.f;

    // The tick she leaves a monster six steps off that loses `share` percent of its life in 500 ticks, -1 if she doesn't.
    constexpr int kLife = 100000, kTicks = 2000;
    const auto left_at = [&](d2d::rules::Boss boss, bool lava, int share) {
        std::ranges::fill(open.walk, std::uint16_t(0));
        if (lava) for (int down = 0; down < open.ds1.height() * 5; ++down) open.walk[std::size_t(down * open.ds1.width() * 5 + 43 * 5)] = 0x0001;
        world.fight.monsters.clear();
        auto& foe = world.fight.monsters.emplace_back(make_monster(*data, data->monsters.by_id.at("fallen1"), 46.f, 41.f, rng, 0));
        foe.id = 1000;
        foe.boss = boss;
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        for (int tick = 0; tick < kTicks; ++tick) {
            // A little hurt and healed again each time, besides what it loses for good.
            foe.hit_points = foe.stats.hit_points = kLife - int(std::int64_t(kLife) * share * tick / 50000) - tick % 2;
            if (foe.hit_points <= 0) return -1;
            std::vector<Command> commands;
            fighter.tick();
            static_cast<void>(fighter.fight(world, walker, commands, 12.f));
            if (fighter.ignores(foe.id)) return tick;
        }
        return -1;
    };
    using d2d::rules::Boss;
    const int falling = left_at(Boss::none, false, 40), tower = left_at(Boss::none, false, 10);
    const int shore = left_at(Boss::none, true, 40), dying = left_at(Boss::none, true, 70);
    const int champion = left_at(Boss::champion, false, 0), hurt = left_at(Boss::champion, false, 20);
    std::printf("left at: falling %d, tower %d, across the lava %d, dying there %d, champion %d, a hurt one %d\n", falling, tower, shore, dying, champion, hurt);
    assert(falling < 0 && tower > 0 && tower < 600);
    assert(shore > 0 && shore < 600 && dying < 0);
    assert(champion > 1000 && champion < 1700 && hurt < 0);

    // Two untouched champions must not take up half the runner's time in an area (6000 ticks).
    world.split_levels = true;
    world.runner_id = lyra.id;
    lyra.offline_follower = true;
    const int stalled = left_at(Boss::champion, false, 0), minion = left_at(Boss::minion, false, 0);
    const int winning = left_at(Boss::champion, false, 20);
    std::printf("runner champion %d minion %d winning %d\n", stalled, minion, winning);
    assert(stalled > 0 && stalled < 600 && minion > 0 && minion < 600 && winning < 0);
    lyra.offline_follower = false;
    world.runner_id = -1;
    world.split_levels = false;

    std::ranges::fill(open.walk, std::uint16_t(0));
    world.fight.monsters.clear();
    for (int member = 0; member < 6; ++member) {
        auto& foe = world.fight.monsters.emplace_back(make_monster(*data, data->monsters.by_id.at("fallen1"), 46.f + float(member % 3) * 0.6f, 41.f + float(member / 3) * 0.6f, rng, 0));
        foe.id = 2000 + member;
    }
    d2d::autopilot::Fighter fighter;
    d2d::autopilot::Walker walker;
    int seen = 0;
    for (; seen < 100; ++seen) {
        bool engaged = false;
        for (const float spot : { 40.f, 20.f }) {
            lyra.player.x = lyra.target_x = lyra.player.goal_x = spot;
            std::vector<Command> commands;
            fighter.tick();
            engaged = fighter.fight(world, walker, commands, 7.5f) || engaged;
        }
        if (!engaged) break;
    }
    std::printf("the pack left after %d sights of it\n", seen);
    assert(seen <= 6 && std::ranges::all_of(world.fight.monsters, [&](const auto& foe) { return fighter.ignores(foe.id); }));
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_long_fight: %s\n", error.what());
    return 1;
}
