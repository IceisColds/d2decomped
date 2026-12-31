// SPDX-License-Identifier: GPL-3.0-or-later
// Definitions for big_bags.hpp. A .d2s keeps an item's column and row in four bits each
// (d2s_items.hpp), so 10 x 15 and the bag's rows 4 to 7 need no new save format; game.exe
// itself refuses a character with an item out there.
#include "big_bags.hpp"

#include "character.hpp"
#include "gamedata.hpp"

#include <d2s_items.hpp>
#include <rules.hpp>
#include <wear.hpp>

#include <algorithm>
#include <cstddef>
#include <vector>

namespace d2d::game {

namespace {

namespace place = d2d::d2s::item_location;
namespace panel = d2d::d2s::item_panel;

constexpr int kSmallTop = 60;   // Inventory.txt's invTop at 800x600; the big panel starts at the screen's

bool in_bag(const d2d::d2s::Item& item) { return item.location == place::kStored && item.panel == panel::kInventory; }

}  // namespace

// ponytail: the 640x480 rows stay as they are: only the first rows of either grid show there.
void set_big_bags(GameData& data, bool enabled) {
    if (enabled == (data.rules.charm_row > 0)) return;
    if (!enabled) {
        data.inv_layout = data.small_inv_layout;
        data.stash_layout = data.small_stash_layout;
        data.rules.charm_row = 0;
        return;
    }
    data.small_inv_layout = data.inv_layout;
    data.small_stash_layout = data.stash_layout;
    data.rules.charm_row = kBagRows;
    for (auto& bag : data.inv_layout) {
        bag.panel_y -= kSmallTop;
        bag.grid_y = kBigBagGridTop;
        bag.rows = 2 * kBagRows;
        for (auto& slot : bag.slots) slot[1] -= kSmallTop;
    }
    for (auto& stash : data.stash_layout) {
        stash.grid_x = kBigStashGridLeft;
        stash.grid_y = kBigStashGridTop;
        stash.cols = kBigStashColumns;
        stash.rows = kBigStashRows;
    }
}

bool past_small_bags(const std::vector<d2d::d2s::Item>& items, bool expansion) {
    constexpr int kStashColumns = 6, kStashRows = 8, kClassicStashRows = 4;
    return std::ranges::any_of(items, [&](const d2d::d2s::Item& item) {
        if (item.location != place::kStored) return false;
        if (item.panel == panel::kInventory) return item.row >= kBagRows;
        return item.panel == panel::kStash && (item.column >= kStashColumns || item.row >= (expansion ? kStashRows : kClassicStashRows));
    });
}

void pack_charms(const GameData& data, Character& character) {
    const auto& tables = data.rules;
    auto& items = character.items;
    if (tables.charm_row <= 0 || std::ranges::any_of(items, [&](const auto& item) { return in_bag(item) && item.row >= tables.charm_row; })) return;
    const auto& layout = data.inv_layout[std::size_t(std::clamp(int(character.header.cls), 0, 6))];
    for (auto& charm : items) {
        if (!in_bag(charm) || !d2d::rules::is_charm(tables, charm)) continue;
        std::vector<const d2d::d2s::Item*> placed;
        for (const auto& other : items) if (in_bag(other) && &other != &charm) placed.push_back(&other);
        const auto [width, height] = d2d::rules::item_size(tables, charm.code);
        const auto [column, row] = d2d::rules::charm_spot(tables, placed, layout.cols, layout.rows, width, height);
        if (row < tables.charm_row) continue;   // no room there: it stays, and rests
        charm.column = column;
        charm.row = row;
    }
}

}  // namespace d2d::game
