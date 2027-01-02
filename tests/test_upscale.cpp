// SPDX-License-Identifier: GPL-3.0-or-later
// test-links:
// test-sources: apps/d2d/render/upscale.cpp
// test-includes: apps/d2d
// The window's xbr filter on made-up pictures: flat colour, straight edges and thin pictures stay as they are, a
// staircase of nearly equal colours is smoothed, and noise comes out as the rule written plainly has it, whatever
// the number of threads.
#include "render/upscale.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <vector>

namespace {

using Bytes = std::vector<std::uint8_t>;

struct Picture {
    int width, height;
    Bytes bytes;
    [[nodiscard]] std::array<int, 4> at(int column, int row) const {
        const auto* pixel = bytes.data() + (std::size_t(std::clamp(row, 0, height - 1)) * std::size_t(width) + std::size_t(std::clamp(column, 0, width - 1))) * 4;
        return { pixel[0], pixel[1], pixel[2], pixel[3] };
    }
};

int apart(const std::array<int, 4>& first, const std::array<int, 4>& second) {
    return 2 * std::abs(first[0] - second[0]) + 4 * std::abs(first[1] - second[1]) + std::abs(first[2] - second[2]);
}

// The rule a corner at a time, each pixel looked up.
Bytes plainly(const Picture& picture) {
    Bytes made;
    for (int row = 0; row < picture.height * 2; ++row)
        for (int column = 0; column < picture.width * 2; ++column) {
            const int across = column % 2 ? 1 : -1, down = row % 2 ? 1 : -1;
            const auto off = [&](int side, int ahead) { return picture.at(column / 2 + side * across, row / 2 + ahead * down); };
            const auto centre = off(0, 0), beside = off(1, 0), over = off(0, 1), corner = off(1, 1);
            const int along = 4 * apart(over, beside) + apart(centre, off(1, -1)) + apart(centre, off(-1, 1)) + apart(corner, off(2, 0)) + apart(corner, off(0, 2));
            const int through = 4 * apart(centre, corner) + apart(over, off(-1, 0)) + apart(over, off(1, 2)) + apart(beside, off(0, -1)) + apart(beside, off(2, 1));
            const auto& nearer = apart(centre, over) <= apart(centre, beside) ? over : beside;
            for (std::size_t channel = 0; channel < 4; ++channel)
                made.push_back(std::uint8_t(along < through ? (centre[channel] + nearer[channel]) / 2 : centre[channel]));
        }
    return made;
}

Bytes filtered(const Picture& picture, int workers) {
    Bytes made;
    d2d::client::upscale(picture.bytes, picture.width, picture.height, made, workers);
    return made;
}

template<class Colour>
Picture painted(int width, int height, Colour&& colour) {
    Picture picture{ width, height, {} };
    for (int row = 0; row < height; ++row)
        for (int column = 0; column < width; ++column)
            for (int channel = 0; channel < 4; ++channel) picture.bytes.push_back(std::uint8_t(channel == 3 ? 255 : colour(column, row, channel)));
    return picture;
}

Bytes doubled(const Picture& picture) {
    Bytes made;
    for (int row = 0; row < picture.height * 2; ++row)
        for (int column = 0; column < picture.width * 2; ++column)
            for (const int value : picture.at(column / 2, row / 2)) made.push_back(std::uint8_t(value));
    return made;
}

}  // namespace

int main() try {
    const auto flat = painted(9, 6, [](int, int, int channel) { return 40 + channel * 30; });
    assert(filtered(flat, 3) == doubled(flat));
    const auto wall = painted(9, 6, [](int column, int, int) { return column < 4 ? 13 : 222; });
    assert(filtered(wall, 3) == doubled(wall));
    const auto floor = painted(9, 6, [](int, int row, int) { return row < 3 ? 13 : 222; });
    assert(filtered(floor, 3) == doubled(floor));

    // A slope whose two sides are grainy: no two neighbours are equal, and its steps are still cut.
    const auto slope = painted(16, 16, [](int column, int row, int) { return (column > row ? 200 : 30) + (column * 3 + row * 5) % 7; });
    const auto smooth = filtered(slope, 4);
    int between = 0;
    for (std::size_t pos = 0; pos < smooth.size(); pos += 4) between += smooth[pos] > 60 && smooth[pos] < 180;
    assert(between >= 20);

    std::uint32_t seed = 4660;
    const auto noise = [&](int, int, int) { return int((seed = seed * 1103515245U + 12345U) >> 16 & 0xff); };
    for (const auto& [width, height] : { std::array{ 1, 1 }, std::array{ 1, 7 }, std::array{ 7, 1 }, std::array{ 2, 3 }, std::array{ 33, 21 } }) {
        const auto picture = painted(width, height, noise);
        const auto expected = plainly(picture);
        for (const int workers : { 1, 4, 99 }) assert(filtered(picture, workers) == expected);
    }

    // A round part kept plain, over the picture's edge too: doubled inside it, the filter's outside.
    const auto picture = painted(33, 21, noise);
    const auto sharp = doubled(picture), soft = filtered(picture, 4);
    auto mixed = soft;
    d2d::client::keep_plain(picture.bytes, 33, 21, 4, 10, 6, mixed);
    for (int row = 0; row < 42; ++row)
        for (int column = 0; column < 66; ++column) {
            const int across = column / 2 - 4, down = row / 2 - 10;
            const auto& wanted = across * across + down * down <= 36 ? sharp : soft;
            for (int channel = 0; channel < 4; ++channel) {
                const auto spot = std::size_t((row * 66 + column) * 4 + channel);
                assert(mixed[spot] == wanted[spot]);
            }
        }

    bool refused = false;
    try {
        Bytes made;
        d2d::client::upscale(flat.bytes, 10, 6, made);
    } catch (const std::invalid_argument&) { refused = true; }
    assert(refused);
    std::puts("OK: the xbr filter");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_upscale: %s\n", error.what());
    return 1;
}
