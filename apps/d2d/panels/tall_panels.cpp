// SPDX-License-Identifier: GPL-3.0-or-later
// Definitions for panels/tall_panels.hpp.
#include "panels/tall_panels.hpp"

#include "panels/panels.hpp"
#include "panels/storage_close.hpp"
#include "render/canvas.hpp"
#include "scene.hpp"
#include "screen.hpp"

#include <big_bags.hpp>
#include <d2s_items.hpp>
#include <dc6.hpp>
#include <gamedata.hpp>
#include <wear.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace d2d::client {

namespace {

// invchar6.dc6's frames 4..7, the inventory: 2 x 2, 256 + 64 wide, 256 + 176 tall. Its grid starts
// at row 255, four rows of 29; plain stone lies over it from 240.
constexpr std::uint32_t kWide = 320, kTall = 432, kFirst = 4;
constexpr std::uint32_t kStone = 240, kOverGrid = 250, kGrid = 255, kGridEnd = 371, kCell = 29;

struct Builder {
    const d2d::dc6::Sprite& art;
    d2d::dc6::Frame made{};

    void rows(std::uint32_t from, std::uint32_t until) {
        for (std::uint32_t row = from; row < until; ++row)
            for (const std::uint32_t side : { 0U, 1U }) {
                const auto& upper = art.frame(0, kFirst + side);
                const auto& frame = row < upper.height ? upper : art.frame(0, kFirst + 2 + side);
                const auto start = std::ptrdiff_t(row < upper.height ? row : row - upper.height) * std::ptrdiff_t(frame.width);
                made.pixels.insert(made.pixels.end(), frame.pixels.begin() + start, frame.pixels.begin() + start + std::ptrdiff_t(frame.width));
            }
        made.height += until - from;
    }
};

bool as_expected(const d2d::dc6::Sprite& art) {
    if (art.frames_per_direction() < kFirst + 4) return false;
    const auto& corner = art.frame(0, kFirst);
    const auto& last = art.frame(0, kFirst + 3);
    return corner.width + last.width == kWide && corner.height + last.height == kTall
        && art.frame(0, kFirst + 1).width == last.width && art.frame(0, kFirst + 1).height == corner.height
        && art.frame(0, kFirst + 2).width == corner.width && art.frame(0, kFirst + 2).height == last.height;
}

}  // namespace

TallPanels make_tall_panels(const d2d::dc6::Sprite& inventory) {
    TallPanels panels;
    if (!as_expected(inventory)) return panels;
    Builder bag{ .art = inventory };
    bag.made.width = kWide;
    bag.rows(0, kStone);
    bag.rows(kOverGrid, kGridEnd);
    bag.rows(kGrid, kTall);
    panels.bag = bag.made;
    Builder stash{ .art = inventory };
    stash.made.width = kWide;
    stash.rows(kStone, kStone + 12);
    stash.rows(kStone, kStone + 12);
    stash.rows(kOverGrid, kGrid);
    // The first row once (its top edge is the grid's own), the three under it over and over.
    constexpr int kInner = d2d::game::kBagRows - 1;
    stash.rows(kGrid, kGrid + kCell);
    for (int left = d2d::game::kBigStashRows - 1; left > 0; left -= kInner)
        stash.rows(kGrid + kCell, kGrid + kCell + std::uint32_t(std::min(left, kInner)) * kCell);
    stash.rows(kGridEnd, kTall);
    panels.stash = stash.made;
    return panels;
}

StashSpots stash_spots(bool expansion) {
    if (big_panels()) {
        const int left = panel_dx(), foot = kTallStashFoot;
        return { .coin = { left + 84, foot + 38 }, .gold = { left + 108, foot + 37 }, .hint = { left + 84, foot + 56 },
                 .most = { left + 84, foot + 16 }, .close = { left + 0x12, foot + 45 } };
    }
    const int drop = stash_gold_drop(expansion);
    const auto most = stash_max_line(expansion, panel_dx(), panel_foot());
    const auto close = stash_close(expansion, panel_dx(), panel_foot());
    return { .coin = { panel_at_x(75), panel_at_y(40) + drop }, .gold = { panel_at_x(165), panel_at_y(40) + drop }, .hint = { panel_at_x(53), panel_at_y(22) + drop },
             .most = { most.left, most.bottom }, .close = { close.left, close.bottom } };
}

bool over_stash_close_at(bool expansion, int mouse_x, int mouse_y) {
    if (!big_panels()) return over_stash_close(expansion, mouse_x, mouse_y, panel_dx(), panel_foot());
    const auto [left, bottom] = stash_spots(expansion).close;
    return mouse_x >= left && mouse_x < left + 0x20 && mouse_y > bottom - 0x20 && mouse_y <= bottom;
}

void draw_charm_half(const Canvas& framebuffer, const Scene& scene, const d2d::game::GameData::InvLayout& layout, const std::vector<d2d::d2s::Item>& items) {
    constexpr Share kFaint{ 9, 1, 10 };
    const auto covered = [&](int column, int row) {
        return std::ranges::any_of(items, [&](const d2d::d2s::Item& item) {
            if (item.location != d2d::d2s::item_location::kStored || item.panel != d2d::d2s::item_panel::kInventory) return false;
            const auto [width, height] = d2d::rules::item_size(scene.rules, item.code);
            return column >= item.column && column < item.column + width && row >= item.row && row < item.row + height;
        });
    };
    for (int row = d2d::game::kBagRows; row < layout.rows; ++row)
        for (int column = 0; column < layout.cols; ++column)
            if (const int left = layout.grid_x + column * layout.box_w, top = layout.grid_y + row * layout.box_h; !covered(column, row))
                framebuffer.box(left, top, left + layout.box_w, top + layout.box_h, { 200, 130, 50, 255 }, kFaint);
    const int line = layout.grid_y + d2d::game::kBagRows * layout.box_h;   // under the items: one across it covers it
    framebuffer.box(layout.grid_x, line - 1, layout.grid_x + layout.cols * layout.box_w, line + 1, { 190, 150, 70, 255 });
}

}  // namespace d2d::client
