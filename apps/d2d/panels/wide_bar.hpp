// SPDX-License-Identifier: GPL-3.0-or-later
// The classic bar at a widescreen's width, made of the game's own art.
#pragma once

#include <dc6.hpp>
#include <palette.hpp>

namespace d2d::client {

// 800ctrlpnl7's ends at the edges, its middle in the middle and plain stone from invchar6 between.
// An empty frame when the art isn't the game's own in size.
[[nodiscard]] dc6::Frame make_wide_bar(const dc6::Sprite& bar, const dc6::Sprite& panels, const palette::Palette& colours, int width);

}  // namespace d2d::client
