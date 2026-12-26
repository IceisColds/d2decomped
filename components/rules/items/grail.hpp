// SPDX-License-Identifier: GPL-3.0-or-later
// The shared stash's grail (a d2d addition, deviations.md): one slot for
// each unique, set item and rune the tables have, sorted into categories.
#pragma once

#include "rules.hpp"

#include <d2s_items.hpp>

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace d2d::rules {

enum class GrailKind : std::uint8_t { kUnique, kSet, kRune };

// `row`: in Tables::uniques or Tables::sets, or the rune's number. `category`: in Grail::categories.
struct GrailSlot { GrailKind kind = GrailKind::kUnique; int row = 0; std::string code; int category = 0; };

inline constexpr int kGrailColumns = 5, kGrailRows = 3, kGrailPageSize = kGrailColumns * kGrailRows;

struct Grail {
    std::vector<GrailSlot> slots;                        // category by category
    std::vector<std::string_view> categories;            // those with a slot
    std::vector<int> first;                              // each category's first slot, then slots.size()
    std::map<std::pair<GrailKind, int>, int> by_row;     // a kind and row's slot

    [[nodiscard]] int pages(int category) const;         // 0 for no such category
    // The slots page `page` of `category` shows: [first, second).
    [[nodiscard]] std::pair<int, int> page_slots(int category, int page) const;
};

Grail grail_of(const Tables& tables, bool expansion);
// The slot an item fills, -1 none: a unique or set item (identified) or a rune.
int grail_slot(const Grail& grail, const d2d::d2s::Item& item);

}  // namespace d2d::rules
