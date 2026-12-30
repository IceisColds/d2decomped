// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "autopilot/camp.hpp"

#include <rules.hpp>
#include <wear.hpp>

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace d2d::client::camp {

using Item = d2d::d2s::Item;

struct Fitting {
    int slot = 0, page = 0, candidate = -1;
    std::uint32_t fingerprint = 0;
    bool gift = false;
    std::string notice;

    [[nodiscard]] static Box option(const Layout& layout, int row) {
        return { layout.left + 246, layout.top + 217 + row * 24, 350, 23 };
    }
    [[nodiscard]] static Box control(const Layout& layout, int index) {
        return { layout.left + 246 + 89 * index, layout.top + 389, 83, 28 };
    }
    static constexpr int kRows = 6;
};

inline bool assignable(const d2d::rules::Tables& tables, const Item& item, int slot) {
    if (!item.uid || item.id < 0 || item.simple || !item.identified || slot < 1 || slot > d2d::d2s::body_location::kLast) return false;
    const auto base = tables.item_base.find(item.code);
    if (base == tables.item_base.end() || base->second.quest || base->second.stackable) return false;
    const auto* info = d2d::rules::info_of(tables, item);
    if (!info || info->type == "ques") return false;
    const auto type = tables.types.find(info->type);
    return type != tables.types.end() && std::ranges::find(type->second.body, slot) != type->second.body.end();
}

inline bool candidate(const d2d::rules::Tables& tables, const Item& item, int slot) {
    return item.location == d2d::d2s::item_location::kStored && item.panel == d2d::d2s::item_panel::kInventory &&
           !item.camp_locked && !(item.flags & 0x100u) && assignable(tables, item, slot);
}

// Work exclusively on a trial inventory. The live owner and donor stay untouched
// until requirements, storage and persistent protection have all succeeded.
inline std::string_view try_fit(const d2d::rules::Tables& tables, const Item& source, bool gift,
                                std::vector<Item>& trial, int slot, const d2d::rules::Wearer& wearer,
                                int needed, int cols, int rows, int& kept) {
    if (!candidate(tables, source, slot)) return "Item no longer available.";
    if (!d2d::rules::can_wear(tables, source, slot, wearer, needed)) return "Cannot wear this item yet.";
    const auto found = std::ranges::find(trial, source.id, &Item::id);
    std::optional<Item> hand;
    if (gift) {
        if (found != trial.end()) return "Conflicting item id.";
        hand = source;
    } else if (found == trial.end() || found->uid != source.uid || !candidate(tables, *found, slot) ||
               !d2d::rules::pick_up(trial, hand, std::size_t(found - trial.begin()))) return "Bag changed.";
    // The requested slot may be replaced by hand. A second slot never is.
    int replaced = -1;
    for (auto& item : trial) {
        if (worn_slot(item) == slot) {
            replaced = item.id;
            if (item.camp_locked) return "Unlock first to change gear.";
        }
    }
    if (!d2d::rules::equip(tables, trial, hand, slot, wearer, needed, cols, rows, &kept))
        return "Check hand locks and bag space.";
    if (hand) {
        if (hand->id != replaced) return "Would displace the other hand.";
        std::vector<const Item*> placed;
        for (const auto& item : trial)
            if (item.location == d2d::d2s::item_location::kStored && item.panel == d2d::d2s::item_panel::kInventory)
                placed.push_back(&item);
        const auto [wide, high] = d2d::rules::item_size(tables, hand->code);
        const auto [column, row] = d2d::rules::free_spot(tables, placed, cols, rows, wide, high, true);
        if (column < 0 || !d2d::rules::put_in_grid(tables, trial, hand, d2d::d2s::item_panel::kInventory,
                                                   cols, rows, column, row) || hand) return "No space for the old item.";
    }
    const auto put = std::ranges::find(trial, source.id, &Item::id);
    if (put == trial.end() || worn_slot(*put) != slot || put->uid != source.uid) return "Cannot equip here.";
    put->camp_locked = true;
    return {};
}

inline bool kept_others(const std::vector<Item>& before, const std::vector<Item>& after, int slot) {
    for (const auto& worn : before) {
        if (!worn_slot(worn) || worn.slot == slot) continue;
        const auto found = std::ranges::find(after, worn.id, &Item::id);
        if (found == after.end() || worn_slot(*found) != worn.slot ||
            (d2d::rules::item_usable(worn) && !d2d::rules::item_usable(*found))) return false;
    }
    return true;
}

}  // namespace d2d::client::camp
