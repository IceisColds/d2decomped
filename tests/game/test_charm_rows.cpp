// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// With the bigger bags on, the charm rows are filled with the best charms by the cell, and loot moves out of their way.

#include <autopilot.hpp>
#include <big_bags.hpp>
#include <character_store.hpp>
#include <charms.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <surplus.hpp>
#include <world.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    namespace panel = d2d::d2s::item_panel;
    using d2d::autopilot::ItemFate;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660, kFireResist = 39;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    set_big_bags(*data, true);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kSorceress, "Charmer", false, true, rng);
    Character character;
    character.name = "Charmer";
    character.character_class = d2d::d2s::kSorceress;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.stats.values[d2d::d2s::kLevel] = 72;
    character.stats.values[d2d::d2s::kGold] = 900000;
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = character.expansion = true;
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    auto& lead = world.lead();
    lead.autopiloted = true;
    const auto* town = data->level(d2d::rules::level_ids::kHarrogath);
    assert(town);
    world.arrive(town, town->start.first, town->start.second, "town");
    world.act_as(lead);
    std::erase_if(lead.character.items, [](const auto& item) { return item.location == d2d::d2s::item_location::kStored; });

    int next_id = 9000;
    const auto give = [&](const char* code, int quality, int resist) {
        d2d::d2s::Item item;
        item.code = code;
        item.quality = quality;
        item.identified = true;
        item.location = d2d::d2s::item_location::kStored;
        item.panel = panel::kInventory;
        item.id = ++next_id;
        if (resist > 0) item.props.push_back({ .stat = kFireResist, .value = resist });
        const auto spot = d2d::autopilot::room_in(world, panel::kInventory, item);
        assert(spot.first >= 0);
        std::tie(item.column, item.row) = spot;
        lead.character.items.push_back(item);
        return item.id;
    };
    const auto fate = [&](int item_id) {
        const auto held = std::ranges::find(lead.character.items, item_id, &d2d::d2s::Item::id);
        assert(held != lead.character.items.end());
        return d2d::autopilot::fate_of(world, *held);
    };
    // Nine columns of four small ones and a large: a fourth cell is left, and the weakest find no place.
    const int large = give("cm3", 4, 30);
    std::array<int, 39> small{};
    for (std::size_t index = 0; index < small.size(); ++index) small[index] = give("cm1", 4, index < 2 ? 5 : 11);
    const int dud = give("cm1", 4, 0);
    assert(fate(large) == ItemFate::keep && fate(dud) == ItemFate::sell);
    for (std::size_t index = 0; index < small.size(); ++index) assert((fate(small[index]) == ItemFate::keep) == (index >= 2));

    // Loot has the charm rows: it moves up, then the charm down.
    std::erase_if(lead.character.items, [](const auto& item) { return item.location == d2d::d2s::item_location::kStored; });
    const int charm = give("cm1", 4, 11);
    auto& items = lead.character.items;
    const auto piece = [&](int item_id) { return std::ranges::find(items, item_id, &d2d::d2s::Item::id); };
    assert(piece(charm)->row >= kBagRows);
    piece(charm)->row = 0;
    piece(charm)->column = 0;
    std::vector<int> potions;
    for (int cell = 0; cell < 40; ++cell) {
        potions.push_back(give("mp1", 2, 0));
        piece(potions.back())->column = cell % 10;
        piece(potions.back())->row = kBagRows + cell / 10;
    }
    const auto obey = [&] {
        std::vector<Command> orders;
        if (!d2d::autopilot::settle_charm(world, orders)) return false;
        assert(orders.size() == 2);
        const auto* taken = std::get_if<cmd::ToCursor>(&orders[0]);
        const auto* laid = std::get_if<cmd::ToGrid>(&orders[1]);
        assert(taken && laid);
        piece(taken->item)->column = laid->col;
        piece(taken->item)->row = laid->row;
        return true;
    };
    const bool made_way = obey();
    assert(made_way && piece(charm)->row == 0);
    const bool moved_down = obey();
    assert(moved_down && piece(charm)->row >= kBagRows);
    const bool more = obey();
    assert(!more);

    // One in the stash is fetched while there's a place, a person's isn't.
    const int stashed = give("cm1", 4, 11);
    piece(stashed)->panel = panel::kStash;
    assert(d2d::autopilot::grown_into(world).item == stashed);
    piece(stashed)->uid = 77;
    world.by_hand.gear.insert(77);
    assert(d2d::autopilot::grown_into(world).item != stashed);
    std::puts("OK: the charm rows hold the best charms");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_charm_rows: %s\n", error.what());
    return 1;
}
