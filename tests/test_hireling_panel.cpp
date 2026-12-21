// SPDX-License-Identifier: GPL-3.0-or-later
// test-links:
// test-includes: apps/d2d
// The Hireling screen's window (UI 0x24, FUN_004929f0): the left-panel spot
// at 800x600, 320 x 432. A click on the panel, its stats or its close button
// is the window's; a point beside it is the world's. ClientSession keeps a
// held press there from walking (session/update.cpp, as the Party window).
#include "panels/hireling_window.hpp"

#include <cassert>
#include <cstdio>
#include <exception>

using namespace d2d::client;

int main() try {
    // The panel itself, its four corners inside the half-open box.
    assert(hireling_covers(kHirelingLeft, kHirelingTop));
    assert(hireling_covers(kHirelingLeft + kHirelingWidth - 1, kHirelingTop));
    assert(hireling_covers(kHirelingLeft, kHirelingTop + kHirelingHeight - 1));
    assert(hireling_covers(kHirelingLeft + kHirelingWidth - 1, kHirelingTop + kHirelingHeight - 1));

    // The stats (FUN_0048a890 / FUN_0048a990): Experience at panel y 254,
    // Life at panel (210, 215). Those clicks stay on the Hireling screen.
    assert(hireling_covers(kHirelingLeft + 0xf, kHirelingTop + 254));
    assert(hireling_covers(kHirelingLeft + 210, kHirelingTop + 215));

    // The close button: buysellbtn at (0x50 + 0x110, H - 0x3f - 0x3c).
    constexpr int kCloseX = kHirelingLeft + 0x110;
    constexpr int kCloseBottom = 600 - 0x3f - kHirelingTop;
    assert(hireling_covers(kCloseX, kCloseBottom));
    assert(hireling_covers(kCloseX + 0x10, kCloseBottom - 0x10));

    // Off the window: the world, the HUD below, the right half.
    assert(!hireling_covers(kHirelingLeft - 1, kHirelingTop));
    assert(!hireling_covers(kHirelingLeft, kHirelingTop - 1));
    assert(!hireling_covers(kHirelingLeft + kHirelingWidth, kHirelingTop));
    assert(!hireling_covers(kHirelingLeft, kHirelingTop + kHirelingHeight));
    assert(!hireling_covers(500, 300));
    assert(!hireling_covers(200, 550));

    // A press on the stats line is the window's: the flags go, press_on_ui
    // holds, and a click beside the panel is left for the world.
    bool press = true, release = true, rpress = true, press_on_ui = false;
    hireling_take_click(hireling_covers(kHirelingLeft + 210, kHirelingTop + 215), press, release, rpress, press_on_ui);
    assert(!press && !release && !rpress && press_on_ui);
    press = true; release = false; rpress = false; press_on_ui = false;
    hireling_take_click(hireling_covers(500, 300), press, release, rpress, press_on_ui);
    assert(press && !press_on_ui);

    std::printf("OK: the Hireling screen's window takes its clicks\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_hireling_panel: %s\n", error.what());
    return 1;
}
