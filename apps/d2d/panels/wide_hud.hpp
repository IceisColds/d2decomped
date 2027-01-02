// SPDX-License-Identifier: GPL-3.0-or-later
// Edge anchors in the full frame. Mouse coordinates start at the centred UI.
#pragma once

namespace d2d::client {

// How far the Party button and the autopilot's box move down when the party's portraits and names are over them.
inline constexpr int kPortraitsDrop = 44;

// draw_hud has painted its globes since the window last took a frame.
inline bool g_globes_drawn = false;

struct HudEdges {
    int width, classic;
    constexpr int right() const { return width - classic; }
    constexpr int centre() const { return right() / 2; }
    constexpr int left_mouse(int x) const { return x + centre(); }
    constexpr int right_mouse(int x) const { return left_mouse(x) - right(); }
    constexpr int overlay_mouse(int x, bool expanded) const { return expanded ? x : left_mouse(x); }
    constexpr int map_origin(bool mini, bool left) const { return mini ? (left ? 0 : right()) : centre(); }
    constexpr bool party(int x, int y, int drop = 0) const { return left_mouse(x) >= 80 && left_mouse(x) < 235 && y >= 46 + drop && y < 69 + drop; }
};

}  // namespace d2d::client
