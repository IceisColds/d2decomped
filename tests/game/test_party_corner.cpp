// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A hero sent after one monster sees another round a corner, goes for that, loses sight of it a step on and turns back:
// after a few such turns it leaves the other alone and goes for the first (d2d's own autopilot). A party's leader stood
// so by a cemetery wall in Hell for 3,000 ticks, a tick for Blood Raven, a tick for a zombie of hers.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <fighter.hpp>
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
#include <vector>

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
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    const std::uint32_t now = 3000 * kTickMs;
    world.tick({}, now, now - kTickMs);
    world.fight.monsters.clear();
    // The one it's sent for is behind a wall; the other can be seen from one of the hero's two spots only.
    const auto wall = [&](int sub_x, int sub_y) { open.walk[std::size_t(sub_y * open.ds1.width() * 5 + sub_x)] = 0xffff; };
    for (int across = 195; across <= 205; ++across) wall(across, 225);
    wall(220, 202);
    for (const auto& [spot_x, spot_y] : { std::pair{ 40.f, 50.f }, std::pair{ 48.5f, 40.f } }) {
        auto& foe = world.fight.monsters.emplace_back();
        foe.type = data->monsters.by_id.at("fallen1");
        foe.id = 1000 + int(world.fight.monsters.size());
        foe.hit_points = foe.stats.hit_points = 10000;
        foe.mode = "NU";
        foe.unit.x = spot_x;
        foe.unit.y = spot_y;
    }
    auto& hero = world.lead();
    d2d::autopilot::Fighter fighter;
    d2d::autopilot::Walker walker;
    int turns = 0;
    bool other_before = false;
    for (int tick = 0; tick < 50; ++tick) {
        // Each step brings it to the other spot.
        hero.player.x = hero.target_x = hero.player.goal_x = 40.f;
        hero.player.y = hero.target_y = hero.player.goal_y = tick % 2 == 0 ? 40.f : 40.8f;
        hero.player.walking = false;
        hero.player.path.clear();
        std::vector<Command> commands;
        fighter.tick();
        const bool engaged = fighter.fight(world, walker, commands, 11.f, 0);
        assert(engaged);
        const bool other = fighter.engaged_near(world, 48.5f, 40.f, 1.f);
        if (tick == 0) assert(other);
        if (tick == 1) assert(!other);
        turns += other != other_before;
        other_before = other;
    }
    std::printf("it turned %d times\n", turns);
    assert(turns <= 10);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_corner: %s\n", error.what());
    return 1;
}
