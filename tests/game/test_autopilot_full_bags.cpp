// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Bags full of potions: a shop's shield is weighed all the same, and the fewest potions in its way are sold for it.
// 43 of 160 saved heroes had room for a shield, and the others never bought one.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <protocol.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string_view>
#include <utility>
#include <variant>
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
    auto fresh = new_character(*data, stat::kAssassin, "Vex", false, true, rng);
    Character character;
    character.name = "Vex";
    character.character_class = stat::kAssassin;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.stats.values[stat::kLevel] = 40;
    character.stats.values[stat::kStr] = 100;
    character.items = std::move(fresh.items);
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = true;
    character.expansion = true;
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    auto& items = world.lead().character.items;
    std::erase_if(items, [](const auto& item) { return item.location != stat::item_location::kEquipped || item.slot == stat::body_location::kLeftArm; });

    int next_id = 9000;
    const auto fill = [&](std::string_view code, int count) {
        for (int filled = 0; filled < count; ++filled) {
            d2d::d2s::Item item;
            item.id = ++next_id;
            item.code = code;
            item.quality = 2;
            item.identified = true;
            item.location = stat::item_location::kStored;
            item.panel = stat::item_panel::kInventory;
            const auto [column, row] = d2d::autopilot::room_in(world, item.panel, item);
            if (column < 0) return;
            item.column = column;
            item.row = row;
            items.push_back(std::move(item));
        }
    };
    d2d::rules::Store store;
    store.npc = 0;
    auto& shield = store.tabs.front().emplace_back();
    shield.id = 77;
    shield.code = "lrg";                                         // two cells by three
    shield.quality = 4;
    shield.identified = true;
    shield.props.push_back({ .stat = stat::kFireResist, .value = 30 });

    // Room already: bought, and nothing's sold.
    std::vector<d2d::game::Command> commands;
    assert(d2d::autopilot::improves(world, shield) && d2d::autopilot::potions_in_way(world, shield)->empty());
    assert(!d2d::autopilot::buy_with_room(world, store, shield.id, commands) && commands.size() == 1);

    fill("mp5", 100);
    assert(d2d::autopilot::free_cells(world) == 0);
    assert(d2d::autopilot::improves(world, shield) && d2d::autopilot::potions_in_way(world, shield)->size() == 6);
    commands.clear();
    assert(d2d::autopilot::buy_with_room(world, store, shield.id, commands) && commands.size() == 7);
    for (std::size_t index = 0; index < 6; ++index) assert(std::holds_alternative<cmd::Sell>(commands[index]));
    assert(std::get<cmd::Buy>(commands.back()).item == shield.id);
    std::puts("OK: six potions sold for a shield");

    // The shield on the arm is four tall: it needs a place in the bags too.
    {
        auto& worn = items.emplace_back();
        worn.id = ++next_id;
        worn.code = "gts";
        worn.quality = 2;
        worn.identified = true;
        worn.durability = worn.max_durability = 40;
        worn.location = stat::item_location::kEquipped;
        worn.slot = stat::body_location::kLeftArm;
    }
    assert(d2d::autopilot::improves(world, shield) && d2d::autopilot::potions_in_way(world, shield)->size() == 8);
    std::erase_if(items, [](const auto& item) { return item.code == "gts"; });
    std::puts("OK: eight for one in a taller shield's place");

    // Rejuvenations stay, and so does whatever isn't a potion.
    std::erase_if(items, [](const auto& item) { return item.location == stat::item_location::kStored; });
    fill("rvl", 100);
    assert(!d2d::autopilot::potions_in_way(world, shield) && !d2d::autopilot::improves(world, shield));
    std::puts("OK: rejuvenation potions stay");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_full_bags: %s\n", error.what());
    return 1;
}
