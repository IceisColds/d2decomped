// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "loot_filter.hpp"

#include <d2s_items.hpp>

#include <optional>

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

[[nodiscard]] bool protected_charm(const d2d::d2s::Item& item, const LootFilter& filter);

}  // namespace d2d::autopilot
