// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: dcc font game
// test-sources: apps/d2d/common.cpp apps/d2d/items/items.cpp apps/d2d/panels/stash_pages.cpp apps/d2d/panels/tall_panels.cpp apps/d2d/render/canvas.cpp apps/d2d/render/draw_list.cpp
// test-includes: apps/d2d
// The shared stash's window at 800x600: every box is on the panel or the strip above it, none
// over another or the close button, and each box answers for its own middle. A missing grail
// item or material is drawn at a quarter of its colours, one that is kept at all of them, and
// the item under the mouse gives its hover text. Made-up rows and one-pixel art.

#include "common.hpp"
#include "panels/panels.hpp"
#include "panels/stash_pages.hpp"
#include "panels/tall_panels.hpp"
#include "scene.hpp"
#include "screen.hpp"

#include <d2s_items.hpp>
#include <dc6.hpp>
#include <grail.hpp>
#include <materials.hpp>
#include <palette.hpp>
#include <protocol.hpp>
#include <world.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <set>
#include <string>
#include <vector>

using namespace d2d::client;
using d2d::game::StashPage;
using d2d::game::StashView;

namespace {

// A 1x1 picture of colour 1, for every item.
const d2d::dc6::Sprite& dot() {
    static const d2d::dc6::Sprite sprite = [] {
        std::vector<std::byte> bytes(28 + 32 + 3);
        auto write32 = [&](std::size_t offset, std::uint32_t value) {
            for (unsigned shift = 0; shift < 4; ++shift) bytes[offset + shift] = std::byte((value >> (8 * shift)) & 255);
        };
        write32(0, 6); write32(16, 1); write32(20, 1); write32(24, 28); write32(32, 1); write32(36, 1); write32(56, 3);
        bytes[60] = std::byte{ 1 }; bytes[61] = std::byte{ 1 }; bytes[62] = std::byte{ 0x80 };
        return d2d::dc6::Sprite(bytes);
    }();
    return sprite;
}

StashView view_of(StashPage page, int tabs) {
    StashView view;
    view.available = true;
    view.page = page;
    view.tab_names.assign(std::size_t(tabs), "");
    return view;
}

bool overlap(const std::array<int, 4>& one, const std::array<int, 4>& other) {
    return one[0] < other[0] + other[2] && other[0] < one[0] + one[2] && one[1] < other[1] + other[3] && other[1] < one[1] + one[3];
}

int red_at(const std::vector<std::uint8_t>& framebuffer, int x, int y) {
    return framebuffer[(std::size_t(y) * kScreenWidth + std::size_t(x)) * 4];
}

const StashBox& box_of(const std::vector<StashBox>& boxes, StashHit hit, int index = -1) {
    for (const auto& box : boxes) if (box.click.hit == hit && box.click.index == index) return box;
    assert(false && "no such box");
    return boxes.front();
}

void test_boxes() {
    for (const auto page : { StashPage::kPersonal, StashPage::kShared, StashPage::kMaterials, StashPage::kGrail })
        for (const int tabs : { 1, 4, 5, 200 })
            for (const int first_tab : { 0, 3, 196 }) {
                const auto view = view_of(page, tabs);
                const auto boxes = stash_boxes(view, first_tab);
                for (std::size_t i = 0; i < boxes.size(); ++i) {
                    const auto& rect = boxes[i].rect;
                    assert(rect[2] > 0 && rect[3] > 0);
                    assert(rect[0] >= 80 && rect[0] + rect[2] <= 400 && rect[1] >= (big_panels() ? kTallStashTop : 36) && rect[1] + rect[3] <= 540);
                    for (std::size_t j = i + 1; j < boxes.size(); ++j) assert(!overlap(rect, boxes[j].rect));
                    const auto hit = stash_hit(view, first_tab, rect[0] + rect[2] / 2, rect[1] + rect[3] / 2);
                    assert(hit.hit == boxes[i].click.hit && hit.index == boxes[i].click.index);
                    for (int y = rect[1]; y < rect[1] + rect[3]; ++y)
                        for (int x = rect[0]; x < rect[0] + rect[2]; ++x)
                            assert(!over_stash_close_at(true, x, y) && !over_stash_close_at(false, x, y));
                }
            }
}

// The bigger stash: its gold and its close button under the grid, on the panel, and nothing else on them.
void test_big_stash() {
    g_big_bags = true;
    test_boxes();
    const auto spots = stash_spots(true);
    for (const auto& [left, bottom] : { spots.coin, spots.gold, spots.hint, spots.most, spots.close })
        assert(left >= 80 && left < 400 && bottom > kTallStashFoot && bottom < kTallStashTop + kTallStashHeight + 16);
    assert(over_stash_close_at(true, spots.close[0] + 9, spots.close[1] - 9) && !over_stash_close_at(true, 0x160 + 5, 470));
    g_big_bags = false;
    assert(stash_spots(true).coin == (std::array{ 155, 100 }) && stash_spots(true).close == (std::array{ 80 + 0x110, 540 - 0x40 }));
}

void test_tabs_shown() {
    const auto tabs_of = [](int tabs, int first_tab) {
        std::set<int> shown;
        for (const auto& box : stash_boxes(view_of(StashPage::kShared, tabs), first_tab)) if (box.click.hit == StashHit::kTab) shown.insert(box.click.index);
        return shown;
    };
    assert((tabs_of(1, 0) == std::set<int>{ 0 }));
    assert((tabs_of(5, 0) == std::set<int>{ 0, 1, 2 }));
    assert((tabs_of(5, 1) == std::set<int>{ 1, 2, 3 }));
    assert(tabs_of(5, 9).empty() && tabs_of(5, -9).empty());
    // The middle of the first tab's place with no tab there.
    const auto rect = box_of(stash_boxes(view_of(StashPage::kShared, 5), 0), StashHit::kTab, 0).rect;
    assert(stash_hit(view_of(StashPage::kShared, 5), 9, rect[0] + rect[2] / 2, rect[1] + rect[3] / 2).hit == StashHit::kNone);
}

// The first tab the strip starts at so `index` shows, moving as little as it can, never past the last page of tabs.
void test_scroll() {
    assert(stash_first_tab(0, kStashTabsShown - 1, 200) == 0);
    assert(stash_first_tab(0, kStashTabsShown, 200) == 1);
    assert(stash_first_tab(9, 4, 200) == 4);
    assert(stash_first_tab(150, -1, 200) == 150);
    assert(stash_first_tab(500, -1, 200) == 200 - kStashTabsShown);
    assert(stash_first_tab(-1, -1, 200) == 0);
    assert(stash_first_tab(3, -1, 2) == 0);
}

void test_name_typed() {
    StashTabs tabs{ .first = 0, .naming = 0, .name = "Ru" };
    edit_tab_name(tabs, "nes", 0);
    assert(tabs.name == "Runes");
    edit_tab_name(tabs, "", 2);
    assert(tabs.name == "Run");
    edit_tab_name(tabs, "", 9);
    assert(tabs.name.empty());
    edit_tab_name(tabs, "1234567890123456789012345", 0);
    assert(tabs.name == "123456789012345" && int(tabs.name.size()) == kStashNameUnits);
}

// Where a name is typed, for the system's keyboard: the tab's own box, the whole strip once it's scrolled away.
void test_name_box() {
    const auto view = view_of(StashPage::kShared, 9);
    assert(!stash_name_box(view, { .first = 2, .naming = -1 }));
    const auto box = stash_name_box(view, { .first = 2, .naming = 3 });
    assert(box && (stash_hit(view, 2, (*box)[0] + 1, (*box)[1] + 1).hit == StashHit::kTab) && stash_hit(view, 2, (*box)[0] + 1, (*box)[1] + 1).index == 3);
    const auto away = stash_name_box(view, { .first = 5, .naming = 0 });
    assert(away && (*away)[2] == 320);
}

// No gap between the strip and the stash's panel (y 60): an item in hand clicked there would fall on the ground.
void test_no_gap() {
    for (int mouse_y = 40; mouse_y < 60; ++mouse_y) assert(over_stash_strip(200, mouse_y));
}

void test_pages() {
    const auto count = [](StashPage page, StashHit hit) {
        int found = 0;
        for (const auto& box : stash_boxes(view_of(page, 1), 0)) found += box.click.hit == hit;
        return found;
    };
    assert(count(StashPage::kMaterials, StashHit::kMaterialCell) == int(d2d::rules::material_slots().size()));
    assert(count(StashPage::kGrail, StashHit::kGrailCell) == d2d::rules::kGrailPageSize);
    assert(count(StashPage::kGrail, StashHit::kCategoryNext) == 1 && count(StashPage::kGrail, StashHit::kPageBack) == 1);
    assert(count(StashPage::kPersonal, StashHit::kGrailCell) == 0 && count(StashPage::kShared, StashHit::kMaterialCell) == 0);
    StashView shut = view_of(StashPage::kGrail, 3);
    shut.available = false;
    assert(stash_boxes(shut, 0).empty());
}

Scene scene_of() {
    Scene scene;
    std::array<d2d::palette::Rgba, 256> entries{};
    entries[1] = { 200, 200, 200, 255 };
    scene.act_pal = d2d::palette::Palette(entries);
    for (const char* code : { "r01", "gcv", "axe" }) {
        auto& info = scene.rules.item_info[code];
        info.width = info.height = 1;
    }
    return scene;
}

void test_drawn_strength() {
    const Scene scene = scene_of();
    // Materials: one amethyst kept, the El rune missing.
    auto view = view_of(StashPage::kMaterials, 1);
    view.materials = { { "gcv", 3u } };
    std::vector<std::uint8_t> framebuffer(std::size_t(kScreenWidth) * kScreenHeight * 4, 90);
    draw_materials(framebuffer, scene, view, true, -1, -1, nullptr, nullptr, {});
    const auto slots = d2d::rules::material_slots();
    const auto boxes = stash_boxes(view, 0);
    int seen = 0;
    for (std::size_t i = 0; i < slots.size(); ++i) {
        const auto& rect = box_of(boxes, StashHit::kMaterialCell, int(i)).rect;
        const int red = red_at(framebuffer, rect[0] + (rect[2] - 1) / 2, rect[1] + (rect[3] - 1) / 2);
        if (slots[i].code == "gcv") { assert(red == 200); ++seen; }
        if (slots[i].code == "r01") { assert(red == 50); ++seen; }
    }
    assert(seen == 2);
    // A classic game has no runes: their cells stay dark.
    draw_materials(framebuffer, scene, view, false, -1, -1, nullptr, nullptr, {});
    for (std::size_t i = 0; i < slots.size(); ++i)
        if (slots[i].code == "r01") {
            const auto& rect = box_of(boxes, StashHit::kMaterialCell, int(i)).rect;
            assert(red_at(framebuffer, rect[0] + (rect[2] - 1) / 2, rect[1] + (rect[3] - 1) / 2) == 0);
        }

    // The grail: two uniques, the second kept.
    d2d::rules::Grail grail;
    grail.categories = { "Axes" };
    grail.first = { 0, 2 };
    for (const int row : { 0, 1 }) {
        grail.slots.push_back({ .kind = d2d::rules::GrailKind::kUnique, .row = row, .code = "axe", .category = 0 });
        grail.by_row[{ d2d::rules::GrailKind::kUnique, row }] = row;
    }
    auto page = view_of(StashPage::kGrail, 1);
    auto& kept = page.items.emplace_back();
    kept.code = "axe"; kept.quality = 7; kept.unique_id = 1; kept.identified = true;
    draw_grail(framebuffer, scene, page, grail, -1, -1, nullptr, nullptr, {});
    const auto cells = stash_boxes(page, 0);
    const auto red_of = [&](int cell) {
        const auto& rect = box_of(cells, StashHit::kGrailCell, cell).rect;
        return red_at(framebuffer, rect[0] + (rect[2] - 1) / 2, rect[1] + (rect[3] - 1) / 2);
    };
    assert(red_of(0) == 50 && red_of(1) == 200 && red_of(2) == 0);

    // Under the mouse: a kept item and a missing one have words, an empty cell none.
    const auto lines_at = [&](int cell) {
        KeptHover tip;
        const auto& rect = box_of(cells, StashHit::kGrailCell, cell).rect;
        draw_grail(framebuffer, scene, page, grail, rect[0] + 5, rect[1] + 5, nullptr, &tip, {});
        return tip.lines.size();
    };
    assert(lines_at(0) >= 1 && lines_at(1) >= 1 && lines_at(2) == 0);
}

}  // namespace

// The client's own reads the picture from the MPQs.
const d2d::dc6::Sprite* d2d::client::Scene::item_sprite(const d2d::d2s::Item&) const { return &dot(); }

int main() try {
    d2d::palette::Palette::set_ramp(100, 100);   // file colours, not the shipped gamma
    test_boxes();
    test_big_stash();
    test_tabs_shown();
    test_scroll();
    test_name_typed();
    test_name_box();
    test_no_gap();
    test_pages();
    test_drawn_strength();
    std::printf("stash layout: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
