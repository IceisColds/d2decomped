// SPDX-License-Identifier: GPL-3.0-or-later
// Only the carved rails repeat. All interactive elements keep their native size.
#pragma once

#include "panels/hud_art.hpp"
#include "panels/wide_hud.hpp"
#include "render/canvas.hpp"
#include "render/draw_list.hpp"

#include <palette.hpp>
#include <picture.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace d2d::client {

inline constexpr int kEnd = 171;   // a figure, its globe and the skill button between its posts

inline void draw_wide_frame(const Canvas& canvas, HudEdges edges, int height) {
    static const auto colours = [] {
        std::array<palette::Rgba, 256> entries{};
        for (std::size_t i = 1; i < entries.size(); ++i)
            entries[i] = { hud_art::kColours[i * 3], hud_art::kColours[i * 3 + 1], hud_art::kColours[i * 3 + 2], 255 };
        return palette::Palette(entries);
    }();
    static const picture::Id life, mana, plate, trim;
    const auto place = [&](const picture::Id& key, std::span<const std::uint8_t> pixels, int width, int left, int limit) {
        const int rows = int(pixels.size()) / width;
        canvas.add({ .pixels = pixels.data(), .picture = key.number, .width = width, .height = rows,
                     .left = left, .top = height - rows, .clip_right = limit, .palettes = &colours });
    };
    place(life, hud_art::kLife, kEnd, 0, kEnd);
    place(mana, hud_art::kMana, kEnd, edges.width - kEnd, edges.width);
    place(plate, hud_art::kPlate, 400, edges.plate(), edges.plate() + 400);
    for (int x = kEnd; x < edges.plate(); x += 64) place(trim, hud_art::kTrim, 64, x, edges.plate());
    for (int x = edges.plate() + 400; x < edges.width - kEnd; x += 64) place(trim, hud_art::kTrim, 64, x, edges.width - kEnd);
}

}  // namespace d2d::client
