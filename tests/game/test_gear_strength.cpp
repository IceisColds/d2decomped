// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Boots whose strength holds up his mail stay on until he has the strength without them.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <vector>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    namespace stat = d2d::d2s;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, stat::kBarbarian, "Rurik", false, true, rng);
    Character character;
    character.name = "Rurik";
    character.character_class = stat::kBarbarian;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = true;
    character.expansion = true;
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    auto& stats = world.lead().character.stats;
    auto& items = world.lead().character.items;
    items.clear();
    stats.values[stat::kLevel] = 40;
    const auto add = [&](const char* code, int id, int which, int value) -> stat::Item& {
        auto& item = items.emplace_back();
        item.code = code;
        item.id = id;
        item.quality = 4;
        item.identified = true;
        item.durability = item.max_durability = 20;
        item.props.push_back({ .stat = which, .value = value });
        return item;
    };
    const auto wear = [&](stat::Item& item, int slot) { item.location = stat::item_location::kEquipped; item.slot = slot; };
    constexpr int kChainMail = 48;                                                        // Armor.txt's reqstr
    wear(add("chn", 901, stat::kMaxLife, 20), stat::body_location::kTorso);
    wear(add("lbt", 902, stat::kStr, 15), stat::body_location::kFeet);
    auto& better = add("lbt", 903, stat::kMaxLife, 60);
    better.location = stat::item_location::kStored;
    better.panel = stat::item_panel::kInventory;
    const auto changes = [&](int strength) {
        stats.values[stat::kStr] = strength;
        std::vector<Command> commands;
        return d2d::autopilot::equip_upgrade(world, commands);
    };
    assert(!changes(kChainMail - 1));
    assert(changes(kChainMail));
    std::puts("OK: nothing he wears is left too heavy for him");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_gear_strength: %s\n", error.what());
    return 1;
}
