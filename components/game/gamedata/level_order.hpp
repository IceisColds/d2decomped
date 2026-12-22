// SPDX-License-Identifier: GPL-3.0-or-later
// A container keyed by level, walked in Levels.txt Id order.
#pragma once

#include "level.hpp"

#include <algorithm>
#include <vector>

namespace d2d::game {

// `by_level`'s entries (a map with `const Level*` keys) by level id, no level first: its own order is the
// levels' addresses, which change from run to run. The pointers hold while entries are added, not erased.
template <class Map>
[[nodiscard]] auto in_level_order(Map& by_level) {
    std::vector<decltype(&*by_level.begin())> entries;
    for (auto& entry : by_level) entries.push_back(&entry);
    std::ranges::sort(entries, {}, [](const auto* entry) { return entry->first ? entry->first->id : -1; });
    return entries;
}

}  // namespace d2d::game
