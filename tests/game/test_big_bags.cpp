// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// The bigger stash and the bag's charm half (big_bags.hpp): the grids on and off, where things go,
// where a charm works, and an item in the last cells through the save. Made-up tables.
#include "stash_fixture.hpp"

#include <big_bags.hpp>
#include <d2s_items.hpp>
#include <inventory.hpp>
#include <rules.hpp>
#include <wear.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <exception>
#include <stdexcept>
#include <utility>
#include <vector>

using d2d::d2s::Item;
namespace rules = d2d::rules;
namespace panel = d2d::d2s::item_panel;

namespace {

// The fixture's tables, its grand charm of game.exe's own type.
struct Bags : d2d::test::StashData {
    Bags() { data.rules.types["lcha"].equiv[0] = "char"; }
};

Item stored(const char* code, int page, int column, int row) {
    Item item;
    item.code = code;
    item.identified = true;
    item.quality = 2;
    item.location = d2d::d2s::item_location::kStored;
    item.panel = page;
    item.column = column;
    item.row = row;
    return item;
}

std::vector<const Item*> pointers(const std::vector<Item>& items) {
    std::vector<const Item*> out;
    out.reserve(items.size());
    for (const auto& item : items) out.push_back(&item);
    return out;
}

void grids() {
    Bags made;
    auto& data = made.data;
    d2d::game::set_big_bags(data, true);
    d2d::game::set_big_bags(data, true);                 // twice: the small ones still known
    assert(data.stash_layout[1].cols == 10 && data.stash_layout[1].rows == 15 && data.inv_layout[3].rows == 8 && data.rules.charm_row == 4);
    d2d::game::set_big_bags(data, false);
    assert(data.stash_layout[1].cols == 6 && data.stash_layout[1].rows == 8 && data.stash_layout[0].rows == 4 && data.inv_layout[3].rows == 4 && data.rules.charm_row == 0);
}

void places() {
    Bags made;
    d2d::game::set_big_bags(made.data, true);
    const auto& tables = made.data.rules;
    std::vector<Item> items;
    const Item charm = stored("cm2", panel::kInventory, 0, 0), helm = stored("uap", panel::kInventory, 0, 0);
    assert(rules::bag_spot(tables, {}, 10, 8, charm).second >= 4 && rules::bag_spot(tables, {}, 10, 8, helm).second == 0);
    for (int column = 0; column < 10; column += 2) for (const int row : { 0, 2 }) items.push_back(stored("uap", panel::kInventory, column, row));
    assert(rules::bag_spot(tables, pointers(items), 10, 8, helm).second == 4);        // the charm half is room too
    std::vector<Item> charms;
    for (int column = 0; column < 10; ++column) for (const int row : { 4, 6 }) charms.push_back(stored("cm2", panel::kInventory, column, row));
    const auto [column, row] = rules::bag_spot(tables, pointers(charms), 10, 8, charm);
    assert(column >= 0 && row < 4);                      // full: it goes in the other half
    std::vector<Item> bag;
    Item found = charm;
    assert(rules::pick_up(tables, bag, found, 10, 8, 0) == rules::Pickup::kGone && bag.front().row >= 4);
    std::vector<Item> across{ stored("uap", panel::kInventory, 0, 3) };              // over the line: both halves know it
    assert(rules::charm_spot(tables, pointers(across), 10, 8, 1, 1) != std::pair(0, 4));
}

void charms_work() {
    Bags made;
    auto& data = made.data;
    d2d::game::Character hero;
    hero.stats.values[d2d::d2s::kLevel] = 99;
    hero.stats.values[d2d::d2s::kStr] = hero.stats.values[d2d::d2s::kDex] = 9;
    hero.items = { stored("cm2", panel::kInventory, 0, 0), stored("cm2", panel::kInventory, 1, 3), stored("cm2", panel::kInventory, 2, 6) };
    d2d::game::settle_requirements(data, hero);
    for (const auto& charm : hero.items) assert(d2d::game::gear_active(charm));       // off: as the original
    d2d::game::set_big_bags(data, true);
    d2d::game::settle_requirements(data, hero);
    assert(!d2d::game::gear_active(hero.items[0]) && !d2d::game::gear_active(hero.items[1]) && d2d::game::gear_active(hero.items[2]));

    hero.items.pop_back();
    hero.items.push_back(stored("uap", panel::kInventory, 4, 0));
    d2d::game::pack_charms(data, hero);                   // a character new to it: the charms move in
    d2d::game::settle_requirements(data, hero);
    assert(hero.items[0].row >= 4 && hero.items[1].row >= 4 && std::pair(hero.items[0].column, hero.items[0].row) != std::pair(hero.items[1].column, hero.items[1].row) && hero.items[2].row == 0);
    assert(d2d::game::gear_active(hero.items[0]) && d2d::game::gear_active(hero.items[1]));
    hero.items.push_back(stored("cm2", panel::kInventory, 9, 0));
    d2d::game::pack_charms(data, hero);                   // no more after that: the player's own order stays
    assert(hero.items[3].row == 0);
}

void past_the_small_ones() {
    using d2d::game::past_small_bags;
    assert(!past_small_bags({ stored("rin", panel::kStash, 5, 7), stored("rin", panel::kInventory, 9, 3), stored("rin", panel::kCube, 0, 3) }, true));
    assert(past_small_bags({ stored("rin", panel::kStash, 5, 7) }, false));
    assert(past_small_bags({ stored("rin", panel::kStash, 6, 0) }, true) && past_small_bags({ stored("rin", panel::kInventory, 0, 4) }, true));
}

void saved() {
    Bags made;
    d2d::game::SharedStash stash;
    stash.kind = { false, true };
    auto& tab = stash.tabs.front();
    tab.items = { stored("rin", panel::kStash, 9, 14), stored("rin", panel::kInventory, 3, 7) };
    const auto bytes = d2d::game::encode_stash(stash, *made.data.item_tables);
    const auto back = d2d::game::decode_stash(bytes, stash.kind, *made.data.item_tables);
    if (!back) throw std::runtime_error(back.error());
    assert(back->tabs.front().items.size() == 2);
    assert(back->tabs.front().items[0].column == 9 && back->tabs.front().items[0].row == 14 && back->tabs.front().items[1].row == 7);
}

}  // namespace

int main() try {
    grids();
    places();
    charms_work();
    past_the_small_ones();
    saved();
    std::puts("test_big_bags: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_big_bags: %s\n", error.what());
    return 1;
}
