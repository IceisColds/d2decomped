// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "loot_filter.hpp"

#include <d2s_items.hpp>

#include <algorithm>
#include <array>
#include <optional>
#include <vector>

namespace d2d::rules { struct Tables; }

namespace d2d::autopilot {

// Absence of a grade means unknown, including before identification.
struct TradeGrade {
    float points, maximum, stash_at;
    [[nodiscard]] bool valuable() const { return points >= stash_at; }
};

[[nodiscard]] std::optional<TradeGrade> trade_grade(const d2d::d2s::Item& item, std::string_view type = {}, const LootFilter& filter = {});

// Use the same type lookup for the loot log and for every party member.
[[nodiscard]] std::optional<TradeGrade> grade_of(const d2d::rules::Tables& tables, const d2d::d2s::Item& item);

// Score only after the level check. Either ring slot can be replaced, but a
// single-slot item must beat the gear in its own slot. A zero slot is unused.
template <typename Score>
[[nodiscard]] bool future_upgrade(int levels_short, std::array<int, 2> slots, const d2d::d2s::Item& candidate,
                                  const std::vector<d2d::d2s::Item>& items, Score score) {
    constexpr int kLevelsAhead = 10;
    if (levels_short <= 0 || levels_short > kLevelsAhead) return false;
    const float value = score(candidate);
    for (const int slot : slots) {
        if (slot == 0) continue;
        const auto worn = std::ranges::find_if(items, [&](const auto& item) {
            return item.location == d2d::d2s::item_location::kEquipped && item.slot == slot;
        });
        const float current = worn == items.end() ? 0.f : score(*worn);
        if (value > current + 2.f) return true;
    }
    return false;
}

[[nodiscard]] bool protected_charm(const d2d::d2s::Item& item, const LootFilter& filter);

}  // namespace d2d::autopilot
