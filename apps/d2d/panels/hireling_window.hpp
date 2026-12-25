// SPDX-License-Identifier: GPL-3.0-or-later
// The Hireling screen's window (UI 0x24, FUN_004929f0): the left-panel spot
// (0x7a2858, -0x7a285c; `left`, `top`: panel_dx(), panel_dy(), 800x600's by default), 320 x 432. A click there is the panel's.
#pragma once

namespace d2d::client {

inline constexpr int kHirelingLeft = 0x50, kHirelingTop = 0x3c;
inline constexpr int kHirelingWidth = 320, kHirelingHeight = 432;

[[nodiscard]] constexpr bool hireling_covers(int mouse_x, int mouse_y, int left = kHirelingLeft, int top = kHirelingTop) {
    return mouse_x >= left && mouse_x < left + kHirelingWidth
        && mouse_y >= top && mouse_y < top + kHirelingHeight;
}

// The window takes the click: the press flags go, and a press sets
// press_on_ui so the held frames that follow walk no one.
inline void hireling_take_click(bool covers, bool& press_this_frame, bool& release_this_frame,
                                bool& rpress_this_frame, bool& press_on_ui) {
    if (!covers) return;
    if (press_this_frame) press_on_ui = true;
    press_this_frame = release_this_frame = rpress_this_frame = false;
}

}  // namespace d2d::client
