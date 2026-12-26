// SPDX-License-Identifier: GPL-3.0-or-later
// Definitions for panels/stash_pages.hpp.
#include "panels/stash_pages.hpp"

#include "common.hpp"
#include "items/items.hpp"
#include "panels/panels.hpp"
#include "scene.hpp"
#include "screen.hpp"

#include <d2s_items.hpp>
#include <font.hpp>
#include <grail.hpp>
#include <materials.hpp>
#include <text_units.hpp>
#include <wear.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace d2d::client {

namespace {

using d2d::game::StashPage;
using d2d::game::StashView;
using Rect = std::array<int, 4>;

constexpr int kStripTop = 36, kStripHeight = 22, kCell = 29;
constexpr int kMaterialsLeft = 96, kMaterialsTop = 123;
// The grail's three rows end over the panel's close button (stash_close), so they start right under the header.
constexpr int kGrailLeft = 95, kGrailTop = 88, kGrailWidth = 58, kGrailHeight = 116, kHeaderTop = 66, kHeaderHeight = 18;
constexpr Rect kStrip{ 80, kStripTop, 320, kStripHeight };
constexpr int kPanelTop = 60;   // the stash's own panel: no gap an item in hand falls through
constexpr Rect kPageArea{ 90, 64, 300, 374 };
constexpr Rect kCategoryName{ 108, kHeaderTop, 136, kHeaderHeight }, kFound{ 258, kHeaderTop, 72, kHeaderHeight }, kPageNumber{ 344, kHeaderTop, 28, kHeaderHeight };
constexpr int kMissing = 64;                         // blit_sprite's shade: a quarter
constexpr std::array<std::uint8_t, 3> kLit{ 255, 200, 60 }, kPlain{ 255, 255, 255 }, kDim{ 150, 150, 150 };

bool inside(const Rect& rect, int x, int y) { return x >= rect[0] && x < rect[0] + rect[2] && y >= rect[1] && y < rect[1] + rect[3]; }

void paint(std::vector<std::uint8_t>& framebuffer, const Rect& rect, std::uint8_t grey) {
    for (int y = rect[1]; y < rect[1] + rect[3]; ++y)
        for (int x = rect[0]; x < rect[0] + rect[2]; ++x) {
            auto* pixel = &framebuffer[(std::size_t(y) * std::size_t(fb_width(framebuffer)) + std::size_t(x)) * 4];
            pixel[0] = pixel[1] = pixel[2] = grey;
        }
}

// `text` in the middle of `rect`, cut to its width.
void label(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const Rect& rect, std::string_view text, const std::array<std::uint8_t, 3>& tint) {
    const auto& font = scene.font_small;
    while (!text.empty() && font.measure(text) > rect[2] - 2) text = d2d::tbl::first_units(text, d2d::tbl::unit_count(text) - 1);
    font.draw_tinted(framebuffer, std::uint32_t(ui_width()), std::uint32_t(ui_height()), scene.act_pal, rect[0] + (rect[2] - font.measure(text)) / 2,
                     rect[1] + (rect[3] - font.line_height()) / 2, text, tint[0], tint[1], tint[2]);
}

void picture(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const d2d::d2s::Item& item, const Rect& rect, bool kept) {
    const auto* sprite = scene.item_sprite(item);
    if (!sprite || sprite->frames_per_direction() == 0) return;
    const auto& frame = sprite->frame(0, 0);
    blit_sprite(framebuffer, frame, scene.item_pal(item, scene.act_pal), rect[0] + (rect[2] - int(frame.width)) / 2,
                rect[1] + (rect[3] - int(frame.height)) / 2, kept ? 256 : kMissing);
}

void hover(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const Rect& rect, std::vector<TextLine> lines, KeptHover* tip) {
    if (tip) *tip = KeptHover{ std::move(lines), rect[0], rect[0] + rect[2], rect[1] + rect[3], rect[1] };
    else draw_hover_text(framebuffer, scene, lines, rect[0], rect[0] + rect[2], rect[1] + rect[3], rect[1]);
}

std::vector<TextLine> words_of(const Scene& scene, const d2d::d2s::Item& item, bool kept, const d2d::rules::Wearer* wearer, const d2d::game::HoverPlace& place) {
    if (kept) return d2d::game::item_lines(scene, item, wearer ? wearer->lvl : 1, wearer, nullptr, place);
    return { d2d::game::item_label(scene, item, place.difficulty) };
}

// A stand-in for what a slot takes, to draw and name it.
d2d::d2s::Item sample(const d2d::rules::GrailSlot& slot) {
    constexpr int kSetQuality = 5, kUniqueQuality = 7;
    d2d::d2s::Item item;
    item.code = slot.code;
    item.identified = true;
    if (slot.kind == d2d::rules::GrailKind::kUnique) { item.quality = kUniqueQuality; item.unique_id = slot.row; }
    if (slot.kind == d2d::rules::GrailKind::kSet) { item.quality = kSetQuality; item.set_id = slot.row; }
    return item;
}

std::string tab_label(const StashView& view, int index) {
    const auto& name = view.tab_names[std::size_t(index)];
    return name.empty() ? std::to_string(index + 1) : name;
}

}  // namespace

bool stash_strip_shown(const StashView& view) { return view.available && large_screen(); }

std::vector<StashBox> stash_boxes(const StashView& view, int first_tab) {
    std::vector<StashBox> boxes;
    if (!stash_strip_shown(view)) return boxes;
    int left = 80;                                      // the words fit in the game's font, whole
    const auto strip = [&](StashHit hit, int width, int index, bool shown) {
        if (shown) boxes.push_back({ { hit, index }, { left, kStripTop, width, kStripHeight } });
        left += width;
    };
    strip(StashHit::kLeft, 14, -1, true);
    strip(StashHit::kPersonal, 62, -1, true);
    for (int place = 0; place < kStashTabsShown; ++place) {
        const int index = first_tab + place;
        strip(StashHit::kTab, 37, index, first_tab >= 0 && index < int(view.tab_names.size()));
    }
    strip(StashHit::kAdd, 14, -1, true);
    strip(StashHit::kRight, 14, -1, true);
    strip(StashHit::kMaterials, 69, -1, true);
    strip(StashHit::kGrail, 36, -1, true);
    if (view.page == StashPage::kMaterials) {
        const auto slots = d2d::rules::material_slots();
        for (std::size_t i = 0; i < slots.size(); ++i)
            boxes.push_back({ { StashHit::kMaterialCell, int(i) }, { kMaterialsLeft + slots[i].col * kCell, kMaterialsTop + slots[i].row * kCell, kCell, kCell } });
    }
    if (view.page == StashPage::kGrail) {
        const auto arrow = [&](StashHit hit, int arrow_left) { boxes.push_back({ { hit, -1 }, { arrow_left, kHeaderTop, 14, kHeaderHeight } }); };
        arrow(StashHit::kCategoryBack, kCategoryName[0] - 14);
        arrow(StashHit::kCategoryNext, kCategoryName[0] + kCategoryName[2]);
        arrow(StashHit::kPageBack, kPageNumber[0] - 14);
        arrow(StashHit::kPageNext, kPageNumber[0] + kPageNumber[2]);
        for (int cell = 0; cell < d2d::rules::kGrailPageSize; ++cell)
            boxes.push_back({ { StashHit::kGrailCell, cell }, { kGrailLeft + cell % d2d::rules::kGrailColumns * kGrailWidth,
                                                              kGrailTop + cell / d2d::rules::kGrailColumns * kGrailHeight, kGrailWidth, kGrailHeight } });
    }
    return boxes;
}

StashClick stash_hit(const StashView& view, int first_tab, int mouse_x, int mouse_y) {
    for (const auto& box : stash_boxes(view, first_tab)) if (inside(box.rect, mouse_x, mouse_y)) return box.click;
    return {};
}

bool over_stash_strip(int mouse_x, int mouse_y) { return mouse_x >= kStrip[0] && mouse_x < kStrip[0] + kStrip[2] && mouse_y >= kStrip[1] && mouse_y < kPanelTop; }

std::optional<Rect> stash_name_box(const StashView& view, const StashTabs& tabs) {
    if (tabs.naming < 0) return std::nullopt;
    for (const auto& box : stash_boxes(view, tabs.first)) if (box.click.hit == StashHit::kTab && box.click.index == tabs.naming) return box.rect;
    return kStrip;
}

bool over_stash_page(int mouse_x, int mouse_y) { return inside(kPageArea, mouse_x, mouse_y); }

int stash_first_tab(int first, int index, int tabs) {
    if (index >= 0) first = std::clamp(first, index - kStashTabsShown + 1, index);
    return std::clamp(first, 0, std::max(0, tabs - kStashTabsShown));
}

void edit_tab_name(StashTabs& tabs, std::string_view typed, int backspaces) {
    tabs.name.append(typed);
    tabs.name.resize(d2d::tbl::first_units(tabs.name, std::size_t(kStashNameUnits)).size());
    for (; backspaces > 0 && !tabs.name.empty(); --backspaces) d2d::tbl::pop_unit(tabs.name);
}

void draw_stash_tabs(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const StashView& view, const StashTabs& tabs,
                     int mouse_x, int mouse_y, KeptHover* tip) {
    const int count = int(view.tab_names.size());
    for (const auto& [click, rect] : stash_boxes(view, tabs.first)) {
        if (rect[1] != kStripTop) continue;
        std::string text;
        bool lit = false, usable = true;
        switch (click.hit) {
            case StashHit::kLeft: text = "<"; usable = tabs.first > 0; break;
            case StashHit::kRight: text = ">"; usable = tabs.first + kStashTabsShown < count; break;
            case StashHit::kAdd: text = "+"; break;
            case StashHit::kPersonal: text = "Personal"; lit = view.page == StashPage::kPersonal; break;
            case StashHit::kMaterials: text = "Materials"; lit = view.page == StashPage::kMaterials; break;
            case StashHit::kGrail: text = "Grail"; lit = view.page == StashPage::kGrail; break;
            default: text = tab_label(view, click.index); lit = view.page == StashPage::kShared && view.index == click.index; break;
        }
        const bool over = inside(rect, mouse_x, mouse_y);
        paint(framebuffer, rect, 0);
        paint(framebuffer, { rect[0] + 1, rect[1] + 1, rect[2] - 2, rect[3] - 2 }, std::uint8_t(lit ? 64 : over && usable ? 48 : 28));
        label(framebuffer, scene, rect, text, lit ? kLit : usable ? kPlain : kDim);
        if (click.hit != StashHit::kTab) continue;
        if (click.index == tabs.naming) hover(framebuffer, scene, rect, { TextLine{ "Name: " + tabs.name + "_" } }, tip);
        else if (over && tabs.naming < 0) hover(framebuffer, scene, rect, { TextLine{ text }, TextLine{ "Right-click to rename" } }, tip);
    }
}

void draw_materials(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const StashView& view, bool expansion,
                    int mouse_x, int mouse_y, const d2d::rules::Wearer* wearer, KeptHover* tip, const d2d::game::HoverPlace& place) {
    paint(framebuffer, kPageArea, 0);
    label(framebuffer, scene, { kPageArea[0], kHeaderTop, kPageArea[2], kHeaderHeight }, "Materials", kLit);
    const auto slots = d2d::rules::material_slots();
    for (const auto& [click, rect] : stash_boxes(view, 0)) {
        if (click.hit != StashHit::kMaterialCell) continue;
        const auto& slot = slots[std::size_t(click.index)];
        if ((slot.expansion && !expansion) || !scene.rules.item_info.contains(std::string(slot.code))) continue;
        const auto pile = std::ranges::find(view.materials, slot.code, &std::pair<std::string, std::uint32_t>::first);
        const bool kept = pile != view.materials.end();
        d2d::d2s::Item item;
        item.code = slot.code;
        item.identified = true;
        picture(framebuffer, scene, item, rect, kept);
        if (kept) {
            const auto count = std::to_string(pile->second);
            const auto& font = scene.font_small;
            font.draw(framebuffer, std::uint32_t(ui_width()), std::uint32_t(ui_height()), scene.act_pal, rect[0] + rect[2] - 1 - font.measure(count), rect[1] + rect[3] - font.line_height(), count);
        }
        if (inside(rect, mouse_x, mouse_y)) hover(framebuffer, scene, rect, words_of(scene, item, kept, wearer, place), tip);
    }
}

void draw_grail(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const StashView& view, const d2d::rules::Grail& grail,
                int mouse_x, int mouse_y, const d2d::rules::Wearer* wearer, KeptHover* tip, const d2d::game::HoverPlace& place) {
    paint(framebuffer, kPageArea, 0);
    const int category = view.index / d2d::game::kGrailCategory, page = view.index % d2d::game::kGrailCategory;
    const auto [first, last] = grail.page_slots(category, page);
    if (category >= 0 && std::size_t(category) < grail.categories.size()) label(framebuffer, scene, kCategoryName, grail.categories[std::size_t(category)], kLit);
    label(framebuffer, scene, kFound, std::to_string(view.grail_found) + "/" + std::to_string(view.grail_total), kPlain);
    label(framebuffer, scene, kPageNumber, std::to_string(page + 1) + "/" + std::to_string(std::max(grail.pages(category), 1)), kPlain);
    for (const auto& [click, rect] : stash_boxes(view, 0)) {
        if (click.hit == StashHit::kCategoryBack || click.hit == StashHit::kPageBack) label(framebuffer, scene, rect, "<", kPlain);
        if (click.hit == StashHit::kCategoryNext || click.hit == StashHit::kPageNext) label(framebuffer, scene, rect, ">", kPlain);
        if (click.hit != StashHit::kGrailCell || first + click.index >= last) continue;
        const int slot = first + click.index;
        const auto kept = std::ranges::find_if(view.items, [&](const d2d::d2s::Item& item) { return d2d::rules::grail_slot(grail, item) == slot; });
        const bool have = kept != view.items.end();
        const d2d::d2s::Item missing = have ? d2d::d2s::Item{} : sample(grail.slots[std::size_t(slot)]);
        const auto& item = have ? *kept : missing;
        picture(framebuffer, scene, item, rect, have);
        if (inside(rect, mouse_x, mouse_y)) hover(framebuffer, scene, rect, words_of(scene, item, have, wearer, place), tip);
    }
}

}  // namespace d2d::client
