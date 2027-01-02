// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A hero alone gets his Insight (d2d's own: game.exe has no autopilot): its last rune comes out of the stash though his
// bags are full, and with no gold to have his guard back he holds it himself.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <crafting.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <mercenaries.hpp>
#include <runewords.hpp>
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

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    data->rules.ladder_runewords = true;
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kPaladin, "Galen", false, true, rng);
    Character paladin;
    paladin.name = "Galen";
    paladin.character_class = d2d::d2s::kPaladin;
    paladin.header = std::move(fresh.header);
    paladin.header.difficulty = { 0, 0x80, 0 };
    paladin.stats = fresh.stats;
    paladin.items = std::move(fresh.items);
    paladin.stats.values[d2d::d2s::kLevel] = 46;
    paladin.stats.values[d2d::d2s::kStr] = 85;
    paladin.stats.values[d2d::d2s::kDex] = 45;
    paladin.stats.values[d2d::d2s::kGold] = 60000;
    const auto& own = data->skills.class_ids[std::size_t(d2d::d2s::kPaladin)];
    paladin.stats.skills[std::size_t(std::ranges::find(own, data->skills.by_name.at("Blessed Hammer")) - own.begin())] = 20;
    paladin.panel = panel_stats(*data, paladin.header, paladin.items, paladin.stats);
    paladin.fresh = true;
    paladin.expansion = true;
    set_map_seed(*data, seed, 1);
    World world(&*data, -1, -1);
    world.enter(std::move(paladin));
    auto& galen = world.lead();
    galen.autopiloted = true;
    const Level* town = data->level(d2d::rules::level_ids::kRogueEncampment);
    assert(town);
    world.arrive(town, town->start.first, town->start.second, "town");
    world.act_as(galen);
    auto& header = galen.character.header;
    for (const auto& row : data->rules.hirelings)
        if (row.version >= 100 && row.difficulty == 2 && d2d::autopilot::guard_with(world, row.id, 40, "Holy Freeze")) header.merc_type = std::uint16_t(row.id);
    header.merc_seed = 77;
    header.merc_exp = 100 * 41 * 40 * 40;
    int next_id = 9000;
    auto& items = galen.character.items;
    const auto give = [&](const char* code, int grid, int sockets = 0) {
        d2d::d2s::Item item;
        item.id = ++next_id;
        item.code = code;
        item.quality = 2;
        item.identified = true;
        item.ilvl = 45;
        item.sockets = sockets;
        item.socketed = sockets > 0;
        item.location = d2d::d2s::item_location::kStored;
        item.panel = grid;
        if (d2d::rules::info_of(data->rules, item)->kind != 0) item.durability = item.max_durability = 40;
        const auto [column, row] = d2d::autopilot::room_in(world, grid, item);
        if (column < 0) return -1;
        item.column = column;
        item.row = row;
        items.push_back(std::move(item));
        return next_id;
    };
    const auto find = [&](int item_id) { return std::ranges::find(items, item_id, &d2d::d2s::Item::id); };
    namespace grid = d2d::d2s::item_panel;
    std::erase_if(items, [](const auto& item) { return item.location == d2d::d2s::item_location::kStored; });
    const int scythe = give("scy", grid::kInventory, 4);
    give("r08", grid::kInventory), give("r07", grid::kInventory);
    std::uint32_t now = 1000;
    const auto carry_out = [&](std::vector<Command> commands) {
        std::vector<Order> orders;
        for (auto& command : commands) orders.push_back({ galen.id, std::move(command) });
        for (int tick = 0; tick < 25; ++tick, now += kTickMs) world.tick(tick == 0 ? orders : std::vector<Order>{}, now + kTickMs, now);
        world.act_as(galen);
    };
    // The Sol from three Amn and a chipped amethyst, alone too.
    give("box", grid::kStash);
    for (int rune = 0; rune < 3; ++rune) give("r11", grid::kStash);
    assert(d2d::autopilot::use_cube(world).empty());                       // no gem
    const int gem = give("gcv", grid::kInventory);
    assert(d2d::autopilot::fate_of(world, *find(gem)) == d2d::autopilot::ItemFate::keep);
    carry_out(d2d::autopilot::use_cube(world));
    assert(std::ranges::count(items, "r12", &d2d::d2s::Item::code) == 1 && std::ranges::count(items, "r11", &d2d::d2s::Item::code) == 0 && find(gem) == items.end());
    std::puts("OK: a Sol from the Cube");
    const int tir = give("r03", grid::kStash);
    while (give("gpr", grid::kInventory) >= 0) {}
    assert(tir >= 0 && d2d::autopilot::free_cells(world) == 0);
    const auto held = items.size();
    carry_out(d2d::autopilot::make_word(world));
    assert(find(scythe) != items.end() && find(scythe)->runeword && items.size() == held - 4);
    std::puts("OK: Insight made with the bags full");

    // For the guard while there's gold to have him back; then it's his own.
    header.merc_dead = true;
    std::vector<Command> commands;
    const auto wears = [&] { commands.clear(); return d2d::autopilot::equip_upgrade(world, commands); };
    assert(d2d::autopilot::for_mercenary(world, *find(scythe)) && !wears());
    galen.character.stats.values[d2d::d2s::kGold] = 300;
    assert(!d2d::autopilot::for_mercenary(world, *find(scythe)) && d2d::autopilot::fate_of(world, *find(scythe)) == d2d::autopilot::ItemFate::keep);
    std::erase_if(items, [](const auto& item) { return item.code == "gpr"; });                          // sold
    assert(wears());
    carry_out(commands);
    assert(find(scythe)->location == d2d::d2s::item_location::kEquipped);
    std::puts("OK: he holds it himself, his guard past paying for");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_own_insight: %s\n", error.what());
    return 1;
}
