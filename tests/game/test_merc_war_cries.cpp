// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// A mercenary keeps each war cry that reaches it (hit 18, FUN_005ab0b0), a state of its own: Shout after Battle Orders
// used to end them. The same one again takes the place of the last.

#include <ai.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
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
    set_map_seed(*data, seed, 0);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kBarbarian, "Shouter", false, true, rng);
    Character made;
    made.name = "Shouter";
    made.character_class = d2d::d2s::kBarbarian;
    made.header = std::move(fresh.header);
    made.header.merc_seed = 77;
    made.header.merc_type = 0;                                   // Act 1's rogue
    made.stats = fresh.stats;
    made.items = std::move(fresh.items);
    made.panel = panel_stats(*data, made.header, made.items, made.stats);
    World world(&*data, -1, -1);
    world.enter(std::move(made));
    world.act_as(world.lead());
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    auto& hero = world.lead();
    hero.player.x = hero.target_x = hero.player.goal_x = 40.5f;
    hero.player.y = hero.target_y = hero.player.goal_y = 40.5f;
    world.spawn_merc();
    assert(hero.merc);
    std::uint32_t now = 3000 * kTickMs;
    const auto shout = [&](const char* name, int level) {
        Fight::Caster shouting;
        shouting.level = level;
        shouting.x = shouting.to_x = float(hero.player.x);
        shouting.y = shouting.to_y = float(hero.player.y);
        hero.merc->unit.x = hero.player.x + 1;
        hero.merc->unit.y = hero.player.y;
        world.fight.fire(*data->skills.get(data->skills.by_name.at(name)), now, shouting);
        for (int frame = 0; frame < 40; ++frame) {
            now += kTickMs;
            world.fight.monsters.clear();
            world.tick({}, now, now - kTickMs);
        }
    };
    const int plain_life = world.fight.merc_max_life(), plain_defense = world.fight.merc_cry_stat(d2d::d2s::kSkillArmorPercent);
    shout("Battle Orders", 5);
    const int life = world.fight.merc_max_life();
    assert(life > plain_life && plain_defense == 0);
    shout("Shout", 5);
    const int both_life = world.fight.merc_max_life(), defense = world.fight.merc_cry_stat(d2d::d2s::kSkillArmorPercent);
    std::printf("life %d, %d with Battle Orders, %d with Shout after it; defense +%d%%\n", plain_life, life, both_life, defense);
    assert(both_life == life && defense > 0);
    shout("Battle Orders", 5);
    const auto held = hero.merc_cries.size();
    const int again = world.fight.merc_max_life();
    assert(held == 2 && again == life);
    // They run out each in its own time, and its life comes down with Battle Orders.
    for (auto& cry : hero.merc_cries) if (cry.skill == data->skills.by_name.at("Battle Orders")) cry.until = now;
    hero.merc->hit_points = life;
    now += kTickMs;
    world.tick({}, now, now - kTickMs);
    const auto left = hero.merc_cries.size();
    assert(left == 1 && hero.merc->hit_points <= plain_life && world.fight.merc_max_life() == plain_life);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_merc_war_cries: %s\n", error.what());
    return 1;
}
