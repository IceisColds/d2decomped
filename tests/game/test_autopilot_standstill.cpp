// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Two minutes with nothing gained and nowhere new begin a new game. The way out of town after a trip there isn't that,
// when something was killed since the last one; round and round with nothing gained is, potions drunk or not.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>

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
    set_map_seed(*data, seed, 0);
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
    World world(&*data, -1, -1);
    world.enter(std::move(character));

    d2d::autopilot::Brain brain;
    brain.set_enabled(true);
    // So many ticks on `id` with the world standing still, as over ground walked before; whether a new game was begun.
    const auto stays = [&](int id, int ticks) {
        const auto& level = *data->level(id);
        const auto [spot_x, spot_y] = level.nearest_free(float(level.ds1.width()) / 2, float(level.ds1.height()) / 2);
        world.arrive(&level, spot_x, spot_y, "a test");
        for (int tick = 0; tick < ticks; ++tick) {
            world.fight.monsters.clear();
            if (brain.tick(d2d::autopilot::snapshot_from(world)).action == d2d::autopilot::ClientAction::save_and_restart) return true;
        }
        return false;
    };
    constexpr int kShort = 20, kLong = 1600;                       // two of them past the two minutes
    const auto trip = [&] { const bool town = stays(ids::kRogueEncampment, kLong); return stays(ids::kBloodMoor, kLong) || town; };
    auto& earned = world.lead().character.stats.values[d2d::d2s::kExp];
    earned = 100;
    const bool settled = stays(ids::kRogueEncampment, kShort) || stays(ids::kBloodMoor, kShort);
    earned += 50;
    const bool after_fight = trip(), after_nothing = trip();
    std::printf("a new game begun: at first %d, on the way out after a fight %d, after nothing %d\n", int(settled), int(after_fight), int(after_nothing));
    std::fflush(stdout);
    assert(!settled && !after_fight && after_nothing);

    // Drinking one after another gains nothing.
    auto& items = world.lead().character.items;
    d2d::d2s::Item potion;
    potion.id = 9001;
    potion.code = "hp1";
    potion.identified = true;
    potion.location = d2d::d2s::item_location::kStored;
    potion.panel = d2d::d2s::item_panel::kStash;
    bool drinking = false;
    for (int round = 0; round < 60 && !drinking; ++round) {
        if (round % 2 == 0) items.push_back(potion);
        else items.pop_back();
        for (int tick = 0; tick < 100 && !drinking; ++tick) {
            world.fight.monsters.clear();
            drinking = brain.tick(d2d::autopilot::snapshot_from(world)).action == d2d::autopilot::ClientAction::save_and_restart;
        }
    }
    std::printf("a new game begun with only potions coming and going: %d\n", int(drinking));
    std::fflush(stdout);
    assert(drinking);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_standstill: %s\n", error.what());
    return 1;
}
