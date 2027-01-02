// SPDX-License-Identifier: GPL-3.0-or-later
// The window's edge-smoothing upscale filter (d2d.cfg `scalemode = xbr`).
#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace d2d::client {

enum class Upscale { off, xbr };

// Packed RGBA rows, twice as wide and high in `output`, which can't be `source`. Throws for a size that doesn't fit.
void upscale(std::span<const std::uint8_t> source, int width, int height, std::vector<std::uint8_t>& output, int workers = 4);

// The round part of `output` over `source`'s (x, y) as the picture has it, each pixel doubled: the filter takes a
// globe's dotted shading for edges and draws worms.
void keep_plain(std::span<const std::uint8_t> source, int width, int height, int x, int y, int radius, std::vector<std::uint8_t>& output);

}  // namespace d2d::client
