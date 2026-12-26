// SPDX-License-Identifier: GPL-3.0-or-later
// The shared stash's materials (a d2d addition, deviations.md): the items
// kept as one pile each, and where each pile's cell is on their page.
#pragma once

#include <span>
#include <string_view>

namespace d2d::rules {

inline constexpr int kMaterialColumns = 10, kMaterialRows = 9;

// `expansion`: only an expansion game has it.
struct MaterialSlot { std::string_view code; int col = 0, row = 0; bool expansion = false; };

std::span<const MaterialSlot> material_slots();
// The slot of an item's code; nullptr: not a material.
const MaterialSlot* material_slot(std::string_view code, bool expansion);

}  // namespace d2d::rules
