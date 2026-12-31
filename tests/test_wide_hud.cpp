// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: dc6 font game palette picture
// test-sources: apps/d2d/render/canvas.cpp apps/d2d/render/draw_list.cpp
// test-includes: apps/d2d
// Edge placement, input transforms and the empty frame without game data.
#include "panels/hud_frame.hpp"
#include "panels/wide_hud.hpp"
#include "render/canvas.hpp"
#include "render/draw_list.hpp"

#include <hud_globe.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <vector>

using namespace d2d::client;

int main() try {
    for (int width : { 640, 800, 802, 1066, 1067, 1400 }) {
        const int classic = width == 640 ? 640 : 800;
        const int offset = (width - classic) / 2;
        const HudEdges edges{ width, classic };
        assert(edges.map_origin(true, false) + classic - 16 == width - 16);
        assert(edges.map_origin(true, true) == 0);
        assert(edges.map_origin(false, false) == offset && edges.map_origin(false, true) == offset);
        assert(edges.overlay_mouse(81 - offset, false) == 81);
        assert(edges.overlay_mouse(81, true) == 81);
        assert(edges.party(80 - offset, 46) && edges.party(234 - offset, 68));
        assert(edges.party(80 - offset, 90, 44) && !edges.party(80 - offset, 68, 44));
        assert(!edges.party(79 - offset, 46) && !edges.party(235 - offset, 68));
        assert(edges.left_mouse(117 - offset) == 117);
        assert(edges.right_mouse(width - 165 - offset) == classic - 165);
        assert(d2d::rules::globe_clicked(edges.left_mouse(69 - offset), 570, width, 600) == 1);
        assert(d2d::rules::globe_clicked(edges.left_mouse(width - 71 - offset), 570, width, 600) == 2);
        if (width <= classic) continue;
        assert(edges.plate() + 200 == width / 2);
        std::vector<std::uint8_t> frame(std::size_t(width) * 600 * 4);
        DrawList list;
        const Canvas recorded(list, width);
        draw_wide_frame(recorded, edges, 600);
        Canvas(frame).clear();
        draw_wide_frame(Canvas(frame), edges, 600);
        assert(recorded.painted() == frame);
        for (int x = 0; x < width; ++x) {
            int layers = 0;
            for (const auto& draw : list.draws)
                if (x >= draw.left && x < draw.left + draw.width && x < draw.clip_right) ++layers;
            assert(layers == 1);
        }
    }
    std::puts("OK: HUD edge anchors and frame");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_wide_hud: %s\n", error.what());
    return 1;
}
