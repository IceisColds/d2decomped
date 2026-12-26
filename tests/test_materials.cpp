// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: rules
// Which items the shared stash keeps as piles, and each pile's own cell
// (rules/items/materials.hpp).
#include <materials.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <exception>
#include <set>
#include <string_view>
#include <utility>

using namespace d2d::rules;

int main() try {
    const auto slots = material_slots();
    assert(slots.size() == 79);
    std::set<std::string_view> codes;
    std::set<std::pair<int, int>> cells;
    for (const auto& slot : slots) {
        assert(slot.code.size() == 3 && codes.insert(slot.code).second);
        assert(slot.col >= 0 && slot.col < kMaterialColumns && slot.row >= 0 && slot.row < kMaterialRows);
        assert(cells.emplace(slot.col, slot.row).second);
        assert(material_slot(slot.code, true) == &slot);
        assert((material_slot(slot.code, false) != nullptr) == !slot.expansion);
    }
    assert(std::ranges::count(slots, false, &MaterialSlot::expansion) == 35);
    assert(material_slot("r33", true)->col == 2 && material_slot("r33", true)->row == 8);
    assert(!material_slot("hp1", true) && !material_slot("key", true) && !material_slot("", true) && !material_slot("r34", true));
    std::puts("test_materials: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_materials: %s\n", error.what());
    return 1;
}
