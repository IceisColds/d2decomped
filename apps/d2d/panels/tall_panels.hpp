// SPDX-License-Identifier: GPL-3.0-or-later
// The big stash's and the bag with its charm half's panels (deviations.md), put together
// from the game's own inventory art with its grid's rows repeated.
#pragma once

#include "screen.hpp"

#include <big_bags.hpp>
#include <d2s_items.hpp>
#include <dc6.hpp>
#include <gamedata.hpp>

#include <array>
#include <vector>

namespace d2d::client {

class Canvas;
struct Scene;

struct TallPanels { d2d::dc6::Frame bag, stash; };
TallPanels make_tall_panels(const d2d::dc6::Sprite& inventory);

inline constexpr int kTallStashTop = 4, kTallStashHeight = 525, kTallBagHeight = 538;
inline constexpr int kTallStashFoot = d2d::game::kBigStashGridTop + d2d::game::kBigStashRows * 29;   // under its grid
// How much lower the bag's gold and close button sit than on the game's own panel.
[[nodiscard]] inline int bag_gold_drop() { return big_panels() ? 46 : 0; }
[[nodiscard]] inline int bag_height() { return big_panels() ? kTallBagHeight : 432; }
[[nodiscard]] inline int bag_close_bottom(int panel_y) { return panel_y + (big_panels() ? kTallBagHeight - 432 : 0) + 416; }

// The stash's gold, its lines and its close button: the game's own places, or the big panel's.
struct StashSpots {
    std::array<int, 2> coin{}, gold{}, hint{}, most{}, close{};   // left, bottom or baseline
};
StashSpots stash_spots(bool expansion);
bool over_stash_close_at(bool expansion, int mouse_x, int mouse_y);

// The line over the charm half, and a faint shade on its cells that no item covers.
void draw_charm_half(const Canvas& framebuffer, const Scene& scene, const d2d::game::GameData::InvLayout& layout, const std::vector<d2d::d2s::Item>& items);

}  // namespace d2d::client
