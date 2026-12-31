// SPDX-License-Identifier: GPL-3.0-or-later
// The bigger stash and the charm half of the bag (a d2d addition, deviations.md).
#pragma once

#include <d2s_items.hpp>

#include <vector>

namespace d2d::game {

struct GameData;
struct Character;

inline constexpr int kBigStashColumns = 10, kBigStashRows = 15, kBagRows = 4;
// The big panels' places on the 800x600 screen (panels/tall_panels.hpp draws them).
inline constexpr int kBigBagGridTop = 245, kBigStashGridLeft = 99, kBigStashGridTop = 33;

// The grids and Tables::charm_row for it on or off. Before a character enters the World.
void set_big_bags(GameData& data, bool enabled);
// Does an item lie where only the big grids reach? Such a character keeps them, whatever the option says.
bool past_small_bags(const std::vector<d2d::d2s::Item>& items, bool expansion);
// A character new to the charm half: the bag's charms move there, those with room.
void pack_charms(const GameData& data, Character& character);

}  // namespace d2d::game
