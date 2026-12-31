// SPDX-License-Identifier: GPL-3.0-or-later
#include "charms.hpp"

#include "gear.hpp"

#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <inventory.hpp>
#include <wear.hpp>

#include <algorithm>
#include <climits>
#include <cstddef>
#include <utility>

namespace d2d::autopilot {

namespace {

using d2d::d2s::Item;
using d2d::game::World;
namespace cmd = d2d::game::cmd;
namespace panel = d2d::d2s::item_panel;
namespace place = d2d::d2s::item_location;

constexpr int kUnique = 7;

bool in_bags(const Item& item) { return item.location == place::kStored && item.panel == panel::kInventory; }

bool is_charm(const World& world, const Item& item) { return d2d::rules::is_charm(world.game_data->rules, item); }

const d2d::game::GameData::InvLayout& bags_of(const World& world) { return world.game_data->inv_layout[std::size_t(world.actor->character.header.cls % 7)]; }

struct Held {
    int id = 0, height = 0;
    float worth = 0.f;                              // a cell
};

Held weigh(const World& world, const Item& item, int item_id) {
    constexpr int kLevelsAhead = 5;                 // one that works that soon is worth its place
    const auto& character = world.actor->character;
    const auto [width, height] = d2d::rules::item_size(world.game_data->rules, item.code);
    const bool soon = d2d::game::required_level(*world.game_data, item, character.header.cls) <= int(character.stats.get(d2d::d2s::kLevel)) + kLevelsAhead;
    return { item_id, height, soon ? gear_score(world, item) / float(std::max(width * height, 1)) : 0.f };
}

}  // namespace

bool charm_half(const World& world) { return world.game_data->rules.charm_row > 0; }

bool loose_charm(const World& world, const Item& item) {
    return charm_half(world) && item.identified && is_charm(world, item) && !world.by_hand.has(item) && (in_bags(item) || item.panel == panel::kStash);
}

// Alex's: a charm works only in its own rows, so what it costs there is another charm's place. Columns are filled best
// charm first, a person's before any.
// ponytail: small charms strewn about can leave no column free for a large one that would fit if they were moved.
bool charm_carried(const World& world, const Item& item) {
    constexpr float kLeast = 1.f;                   // a cell: below it a charm does next to nothing
    if (!charm_half(world) || !item.identified || !is_charm(world, item)) return false;
    const auto& layout = bags_of(world);
    std::vector<int> open(std::size_t(layout.cols), layout.rows - world.game_data->rules.charm_row);
    const auto fits = [&](int height) {
        auto best = open.end();
        for (auto column = open.begin(); column != open.end(); ++column)
            if (*column >= height && (best == open.end() || *column < *best)) best = column;
        if (best == open.end()) return false;
        *best -= height;
        return true;
    };
    std::vector<Held> charms;
    bool own = false;
    for (const auto& other : world.actor->character.items) {
        if (!in_bags(other) || !other.identified || !is_charm(world, other)) continue;
        own = own || &other == &item;
        if (&other != &item && item.quality == kUnique && other.quality == kUnique && other.code == item.code) return false;      // one of a kind
        if (world.by_hand.has(other)) static_cast<void>(fits(d2d::rules::item_size(world.game_data->rules, other.code).second));
        else charms.push_back(weigh(world, other, other.id));
    }
    const int own_id = own ? item.id : INT_MAX;     // a find no better than what's there gives way
    if (!own) charms.push_back(weigh(world, item, own_id));
    std::ranges::sort(charms, [](const Held& one, const Held& two) { return one.worth != two.worth ? one.worth > two.worth : one.id < two.id; });
    for (const auto& held : charms) {
        if (held.worth < kLeast) return false;
        if (fits(held.height) && held.id == own_id) return true;
    }
    return false;
}

// Loot fills the charm half once the rest is full, and a charm found then lies above the line for nothing.
bool settle_charm(const World& world, std::vector<d2d::game::Command>& commands) {
    if (!charm_half(world)) return false;
    const auto& tables = world.game_data->rules;
    const auto& items = world.actor->character.items;
    const auto move = [&](const Item& item, std::pair<int, int> spot) {
        commands.emplace_back(cmd::ToCursor{ item.id });
        commands.emplace_back(cmd::ToGrid{ panel::kInventory, spot.first, spot.second });
        return true;
    };
    bool waiting = false;
    for (const auto& item : items) {
        if (!in_bags(item) || !d2d::rules::charm_rests(tables, item) || world.by_hand.has(item)) continue;
        if (const auto spot = room_in(world, panel::kInventory, item); spot.second >= tables.charm_row) return move(item, spot);
        waiting = true;
    }
    if (!waiting) return false;
    for (const auto& item : items) {
        if (!in_bags(item) || item.row < tables.charm_row || is_charm(world, item) || world.by_hand.has(item)) continue;
        const auto spot = room_in(world, panel::kInventory, item);
        if (spot.first >= 0 && spot.second + d2d::rules::item_size(tables, item.code).second <= tables.charm_row) return move(item, spot);
    }
    return false;
}

}  // namespace d2d::autopilot
