// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Face to face with a monster but a wall between, a fighter doesn't swing at it: the game's blow asks for a clear line
// (Fight::melee_reach_to) and none landed. A Barbarian stood so in the Catacombs, among ten of them, till a new game.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <variant>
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
    const auto make = [&](int cls, const char* name) {
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(4, "Hero"));
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    const std::uint32_t now = 3000 * kTickMs;
    world.tick({}, now, now - kTickMs);
    // A monster 0.8 cells off that never dies, the wall 0.4 off when there is one: swings at it over four seconds.
    const auto swings = [&](bool walled) {
        std::ranges::fill(open.walk, std::uint16_t(0));
        if (walled)
            for (int row = 190; row <= 210; ++row) open.walk[std::size_t(row * open.ds1.width() * 5 + 202)] = 0xffff;
        world.fight.monsters.clear();
        auto& foe = world.fight.monsters.emplace_back();
        foe.type = data->monsters.by_id.at("fallen1");
        foe.id = 1001;
        foe.hit_points = foe.stats.hit_points = 10000;
        foe.mode = "NU";
        foe.unit.x = 40.9f;
        foe.unit.y = 40.1f;
        auto& hero = world.lead();
        hero.player.x = hero.target_x = hero.player.goal_x = 40.1f;
        hero.player.y = hero.target_y = hero.player.goal_y = 40.1f;
        hero.player.walking = false;
        hero.player.path.clear();
        assert(world.fight.melee_reach_to(foe, true) == !walled);
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        int count = 0;
        for (int tick = 0; tick < 100; ++tick) {
            std::vector<Command> commands;
            fighter.tick();
            fighter.fight(world, walker, commands, 10.f);
            count += int(std::ranges::count_if(commands, [](const Command& command) { return std::holds_alternative<cmd::UseSkill>(command); }));
        }
        return count;
    };
    const int clear = swings(false), walled = swings(true);
    std::printf("swings: %d face to face, %d through a wall\n", clear, walled);
    std::fflush(stdout);
    assert(clear > 0 && walled == 0);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_wall_swing: %s\n", error.what());
    return 1;
}
