// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: dcc font game rules
// test-sources: apps/d2d/common.cpp apps/d2d/render/canvas.cpp apps/d2d/render/draw_list.cpp apps/d2d/ui.cpp
// test-includes: apps/d2d
// shade_box halves a rectangle. A widescreen framebuffer is wider than 800,
// and the stride has to be that width: an 800-pixel stride writes the shade
// onto the wrong rows, which is the black lines F10's autopilot HUD drew.
#include "ui.hpp"

#include "common.hpp"
#include "render/canvas.hpp"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <vector>

namespace {

void fill(std::vector<std::uint8_t>& framebuffer, std::uint8_t value) {
    for (std::size_t index = 0; index < framebuffer.size(); index += 4) {
        framebuffer[index] = value;
        framebuffer[index + 1] = value;
        framebuffer[index + 2] = value;
        framebuffer[index + 3] = 255;
    }
}

void expect_rgb(const std::vector<std::uint8_t>& framebuffer, int width, int column, int row, std::uint8_t value) {
    const std::size_t offset = (std::size_t(row) * std::size_t(width) + std::size_t(column)) * 4;
    assert(framebuffer[offset] == value);
    assert(framebuffer[offset + 1] == value);
    assert(framebuffer[offset + 2] == value);
    assert(framebuffer[offset + 3] == 255);
}

}  // namespace

int main() try {
    constexpr int kWide = 1050;
    const int screen_h = int(d2d::client::kScreenHeight);
    const int screen_w = int(d2d::client::kScreenWidth);
    std::vector<std::uint8_t> wide(std::size_t(kWide) * std::size_t(screen_h) * 4);
    fill(wide, 200);
    // The autopilot panel's place. Its shade used to land at row*800+column.
    d2d::client::shade_box(wide, 80, 72, 40, 10);
    expect_rgb(wide, kWide, 80, 72, 100);
    expect_rgb(wide, kWide, 119, 81, 100);
    expect_rgb(wide, kWide, 79, 72, 200);
    expect_rgb(wide, kWide, 120, 72, 200);
    expect_rgb(wide, kWide, 80, 71, 200);
    expect_rgb(wide, kWide, 80, 82, 200);
    // Where the old stride put the panel's top-left pixel.
    const int sheared = 72 * screen_w + 80;
    expect_rgb(wide, kWide, sheared % kWide, sheared / kWide, 200);

    std::vector<std::uint8_t> classic(std::size_t(screen_w) * std::size_t(screen_h) * 4);
    fill(classic, 80);
    d2d::client::shade_box(classic, 10, 20, 4, 3);
    expect_rgb(classic, screen_w, 10, 20, 40);
    expect_rgb(classic, screen_w, 13, 22, 40);
    expect_rgb(classic, screen_w, 9, 20, 80);
    expect_rgb(classic, screen_w, 14, 20, 80);

    std::printf("shade_box widescreen and classic\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
