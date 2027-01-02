// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: dc6 palette picture rules
// test-sources: apps/d2d/panels/wide_bar.cpp
// test-includes: apps/d2d
// Edge placement, input transforms and the stretched classic bar, on made-up art.
#include "panels/wide_bar.hpp"
#include "panels/wide_hud.hpp"

#include <dc6.hpp>
#include <hud_globe.hpp>
#include <palette.hpp>
#include <screen_size.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <span>
#include <utility>
#include <vector>

using namespace d2d::client;

namespace {

using Size = std::pair<int, int>;

// A DC6 of one direction, every pixel of frame f its column + f, never index 0.
d2d::dc6::Sprite made_up(const std::vector<Size>& sizes) {
    std::vector<std::byte> bytes;
    const auto word = [&](std::uint32_t value) { for (int i = 0; i < 4; ++i) bytes.push_back(std::byte((value >> (8 * i)) & 0xff)); };
    for (const std::uint32_t value : { 6U, 1U, 0U, 0U, 1U, std::uint32_t(sizes.size()) }) word(value);
    auto offset = std::uint32_t(24 + 4 * sizes.size());
    const auto coded = [](const Size& size) { return std::uint32_t(size.second * (size.first + (size.first + 126) / 127 + 1)); };
    for (const auto& size : sizes) { word(offset); offset += 32 + coded(size); }
    for (std::size_t frame = 0; frame < sizes.size(); ++frame) {
        const auto& [width, height] = sizes[frame];
        for (const std::uint32_t value : { 0U, std::uint32_t(width), std::uint32_t(height), 0U, 0U, 0U, 0U, coded(sizes[frame]) }) word(value);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                if (x % 127 == 0) bytes.push_back(std::byte(std::min(width - x, 127)));
                bytes.push_back(std::byte(1 + (x + int(frame) * 37 + y * 5) % 250));
            }
            bytes.push_back(std::byte{ 0x80 });
        }
    }
    return d2d::dc6::Sprite(std::span<const std::byte>(bytes));
}

// The bar's ends at the edges and its middle in the middle, as drawn; no hole in the plate between.
void check_bar(int width) {
    const auto bar = made_up({ { 117, 104 }, { 128, 55 }, { 128, 55 }, { 128, 55 }, { 86, 55 }, { 117, 104 } });
    const auto panels = made_up({ { 256, 256 }, { 64, 256 }, { 256, 176 } });
    std::array<d2d::palette::Rgba, 256> greys{};
    for (std::size_t i = 0; i < greys.size(); ++i) greys[i] = { std::uint8_t(i), std::uint8_t(i), std::uint8_t(i), 255 };
    const d2d::palette::Palette colours(greys);
    const auto made = make_wide_bar(bar, panels, colours, width);
    const auto classic = make_wide_bar(bar, panels, colours, 800);
    assert(int(made.width) == width && made.height == 104 && classic.width == 800);
    const auto pixel = [](const d2d::dc6::Frame& frame, int x, int y) { return frame.pixels[std::size_t(y) * frame.width + std::size_t(x)]; };
    // At 800 it's the game's own bar.
    const auto cels = d2d::rules::control_panel_cels({ 800, 600, true });
    for (int cel = 0; cel < cels.count; ++cel) {
        const auto& own = bar.frame(0, std::uint32_t(cel));
        for (int y = 0; y < int(own.height); ++y)
            for (int x = 0; x < int(own.width); ++x)
                assert(pixel(classic, cels.x[std::size_t(cel)] + x, 104 - int(own.height) + y) == pixel(own, x, y));
    }
    for (int y = 0; y < 104; ++y) {
        for (int x = 0; x < 190; ++x) assert(pixel(made, x, y) == pixel(classic, x, y) && pixel(made, width - 1 - x, y) == pixel(classic, 799 - x, y));
        for (int x = 203; x < 596; ++x) assert(pixel(made, (width - 800) / 2 + x, y) == pixel(classic, x, y));
        if (y >= 56) for (int x = 165; x < width - 165; ++x) assert(pixel(made, x, y) != 0);
    }
    assert(make_wide_bar(made_up({ { 10, 10 } }), panels, colours, width).width == 0);   // other art: none
}

}  // namespace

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
        if (classic == 800) check_bar(width);
    }
    std::puts("OK: HUD edge anchors and the wide bar");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_wide_hud: %s\n", error.what());
    return 1;
}
