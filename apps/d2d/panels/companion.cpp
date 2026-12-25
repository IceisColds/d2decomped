// SPDX-License-Identifier: GPL-3.0-or-later
// Definitions for panels/companion.hpp.
#include "panels/companion.hpp"

#include "common.hpp"
#include "game_api.hpp"
#include "panels/hireling.hpp"
#include "panels/panels.hpp"
#include "scene.hpp"
#include "screen.hpp"
#include "skills/tree.hpp"
#include "skills/tree_close.hpp"
#include "ui.hpp"

#include <companion/companion.hpp>
#include <d2s.hpp>
#include <d2s_items.hpp>
#include <font.hpp>
#include <item_text.hpp>
#include <palette.hpp>
#include <skills.hpp>
#include <wear.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>

namespace d2d::client {

namespace {

using Rgb = std::array<std::uint8_t, 3>;
struct Box {
    int left = 0, top = 0, width = 0, height = 0;
    [[nodiscard]] bool holds(int x, int y) const { return x >= left && x < left + width && y >= top && y < top + height; }
};

constexpr int kWidth = 0x140, kHeight = 0x1b0;
int panel_right() { return panel_dx() + kWidth; }                // the left panel's place: panel_dx(), panel_dy()
constexpr int kTabHeight = 20, kLineHeight = 18;                // the page buttons over it, a line of text over those
constexpr int kCloseSize = 0x20;
constexpr Rgb kGold{ 199, 179, 119 }, kBlue{ 105, 105, 255 }, kRed{ 255, 77, 77 }, kWhite{ 255, 255, 255 };

Box page_button(int index) { return { panel_dx() + index * 80, panel_dy() - kTabHeight, 78, kTabHeight }; }

// The Paladin's inventory, moved from the right panel's place to the left's.
Scene::InvLayout gear_layout(const Scene& scene) {
    auto layout = scene.layouts().inv_layout[std::size_t(d2d::rules::kPaladinClass)];
    const int moved = panel_dx() - layout.panel_x;
    layout.panel_x += moved;
    layout.grid_x += moved;
    for (auto& slot : layout.slots) slot[0] += moved;
    return layout;
}

// Each page's close button, where its art has the hole for it.
Box close_box(const Scene& scene, CompanionPanel::Page page, int tree_tab) {
    if (page == CompanionPanel::Page::gear) {
        const auto layout = gear_layout(scene);
        return { layout.panel_x + 0x12, layout.panel_y + 416 - kCloseSize, kCloseSize, kCloseSize };
    }
    if (page == CompanionPanel::Page::skills) {
        const auto close = skill_tree_close(d2d::rules::kPaladinClass, tree_tab, panel_right(), tree_bottom());
        return { close.left, close.bottom - kCloseSize + 1, kCloseSize, kCloseSize };
    }
    return { panel_dx() + 0x110, ui_height() - 0x3f - panel_dy() - kCloseSize, kCloseSize, kCloseSize };
}

int slot_at(const Scene::InvLayout& layout, int x, int y) {
    for (int slot = d2d::d2s::body_location::kFirst; slot <= d2d::d2s::body_location::kLast; ++slot) {
        const auto& box = layout.slots[std::size_t(slot)];
        if (Box{ box[0], box[1], box[2], box[3] }.holds(x, y)) return slot;
    }
    return 0;
}

// The backpack cell under the mouse; an item in hand is drawn centred on it, so its own top-left cell. Column -1: none.
std::pair<int, int> cell_at(const Scene& scene, const Scene::InvLayout& layout, const std::optional<d2d::d2s::Item>& held, int x, int y) {
    if (!Box{ layout.grid_x, layout.grid_y, layout.cols * layout.box_w, layout.rows * layout.box_h }.holds(x, y)) return { -1, -1 };
    if (!held) return { (x - layout.grid_x) / layout.box_w, (y - layout.grid_y) / layout.box_h };
    const auto [width, height] = d2d::rules::item_size(scene.rules, held->code);
    const int column = int(std::floor((float(x - layout.grid_x) - float((width - 1) * layout.box_w) / 2.f) / float(layout.box_w)));
    const int row = int(std::floor((float(y - layout.grid_y) - float((height - 1) * layout.box_h) / 2.f) / float(layout.box_h)));
    return { std::clamp(column, 0, std::max(layout.cols - width, 0)), std::clamp(row, 0, std::max(layout.rows - height, 0)) };
}

template <class Paint>
void each_pixel(std::vector<std::uint8_t>& framebuffer, const Box& box, Paint&& paint) {
    for (int y = std::max(box.top, 0); y < std::min(box.top + box.height, ui_height()); ++y)
        for (int x = std::max(box.left, 0); x < std::min(box.left + box.width, ui_width()); ++x)
            paint(&framebuffer[(std::size_t(y) * std::size_t(ui_width()) + std::size_t(x)) * 4], x, y);
}

void frame_box(std::vector<std::uint8_t>& framebuffer, const Box& box, int thick, const Rgb& colour) {
    each_pixel(framebuffer, box, [&](std::uint8_t* pixel, int x, int y) {
        if (x >= box.left + thick && x < box.left + box.width - thick && y >= box.top + thick && y < box.top + box.height - thick) return;
        std::ranges::copy(colour, pixel);
    });
}

// The game's green and red over a place an item in hand would and wouldn't go.
void tint(std::vector<std::uint8_t>& framebuffer, const Box& box, bool fits) {
    each_pixel(framebuffer, box, [&](std::uint8_t* pixel, int, int) {
        auto& channel = pixel[fits ? 1 : 0];
        channel = std::uint8_t(std::min(255, channel + 64));
    });
}

void shade(std::vector<std::uint8_t>& framebuffer, const Box& box) {
    each_pixel(framebuffer, box, [](std::uint8_t* pixel, int, int) { for (int channel = 0; channel < 3; ++channel) pixel[channel] /= 4; });
}

void words(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const Box& box, const std::string& text, const Rgb& colour) {
    const auto& pal = scene.act_pal.entries().empty() ? scene.pal : scene.act_pal;
    const auto* font = scene.font_small.line_height() > 0 ? &scene.font_small : &scene.font;
    if (font->measure(text) > box.width && scene.font_tiny.line_height() > 0) font = &scene.font_tiny;
    font->draw_tinted(framebuffer, std::uint32_t(ui_width()), std::uint32_t(ui_height()), pal, box.left + std::max((box.width - font->measure(text)) / 2, 0),
                      box.top + glyph_top(*font, (box.height + int(font->sheet().frame(0, 0).height)) / 2), text, colour[0], colour[1], colour[2]);
}

// Cover the player's weapon switches and purse baked into the inventory art.
void gear_labels(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const Scene::InvLayout& layout, const d2d::rules::Wearer& wearer) {
    const auto label = [&](const Box& box, const std::string& text) {
        each_pixel(framebuffer, box, [](std::uint8_t* pixel, int, int) { std::fill_n(pixel, 3, std::uint8_t(9)); });
        frame_box(framebuffer, box, 1, kGold);
        words(framebuffer, scene, box, text, kGold);
    };
    const auto hand = [&](int slot, const std::string& text) {
        const auto& box = layout.slots[std::size_t(slot)];
        label({ box[0] - 4, box[1] - 23, box[2] + 8, 22 }, text);
    };
    hand(d2d::d2s::body_location::kRightArm, "Right");
    hand(d2d::d2s::body_location::kLeftArm, "Left");
    label({ layout.panel_x + 72, layout.panel_y + 388, 214, 26 },
          "Strength " + std::to_string(wearer.str) + "    Dexterity " + std::to_string(wearer.dex));
}

// The class skill under the mouse on the shown tab, -1 none.
int tree_skill(const Scene& scene, int tree_tab, int x, int y) { return skill_at(scene, d2d::rules::kPaladinClass, tree_tab, x, y, panel_right()); }

std::string status(const View::CompanionSheet& sheet, const View::MercSheet& numbers, CompanionPanel::Page page) {
    if (sheet.companion.dead) return sheet.companion.name + " is dead: a hireling captain can bring him back";
    if (page == CompanionPanel::Page::skills) return "Click a skill to learn it, right-click to use it";
    return sheet.companion.name + "   Level " + std::to_string(numbers.level) + "   Life " + std::to_string(std::max(numbers.life, 0)) + " / " + std::to_string(numbers.max_life);
}

}  // namespace

bool CompanionPanel::covers(int mouse_x, int mouse_y) { return Box{ panel_dx(), panel_dy() - kTabHeight - kLineHeight, kWidth, kHeight + kTabHeight + kLineHeight }.holds(mouse_x, mouse_y); }

CompanionAsk CompanionPanel::input(const Scene& scene, const Mouse& mouse, const std::optional<d2d::d2s::Item>& held, const View::CompanionSheet& sheet) {
    using Kind = CompanionAsk::Kind;
    const bool on_close = close_box(scene, page, tree_tab).holds(mouse.x, mouse.y);
    if (mouse.press_this_frame && on_close) { close_down = true; return {}; }
    if (mouse.release_this_frame && std::exchange(close_down, false)) return { .kind = on_close ? Kind::close : Kind::none };
    if (mouse.press_this_frame)
        for (int index = 0; index < 3; ++index)
            if (page_button(index).holds(mouse.x, mouse.y)) { page = Page(index); return {}; }
    if (page == Page::gear && !sheet.companion.dead && mouse.press_this_frame) {
        const auto layout = gear_layout(scene);
        if (const int slot = slot_at(layout, mouse.x, mouse.y); slot > 0) return { .kind = Kind::merc_item, .slot = slot };
        if (const auto [column, row] = cell_at(scene, layout, held, mouse.x, mouse.y); column >= 0) return { .kind = Kind::bag, .column = column, .row = row };
    }
    if (page == Page::skills && !held) {
        if (const int tab = mouse.press_this_frame ? skill_tab_at(mouse.x, mouse.y, panel_right()) : 0; tab > 0) { tree_tab = tab; return {}; }
        const int index = mouse.press_this_frame || mouse.rpress_this_frame ? tree_skill(scene, tree_tab, mouse.x, mouse.y) : -1;
        if (index < 0 || sheet.companion.dead) return {};
        if (mouse.press_this_frame && d2d::rules::companion_can_learn(scene.rules, sheet.companion, index)) return { .kind = Kind::skill, .skill = index };
        const int skill = d2d::rules::companion_skill_id(index);
        if (mouse.rpress_this_frame && skill >= 0 && skill != d2d::rules::kHolyShield && sheet.companion.skills[std::size_t(index)] > 0)
            return { .kind = Kind::pin, .skill = skill };
    }
    return {};
}

void CompanionPanel::draw(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const View::CompanionSheet& sheet, const View::MercSheet& numbers,
                          const std::optional<d2d::d2s::Item>& held, int mouse_x, int mouse_y) const {
    const auto& companion = sheet.companion;
    const Box line{ panel_dx(), panel_dy() - kTabHeight - kLineHeight, kWidth, kLineHeight };
    shade(framebuffer, line);
    words(framebuffer, scene, line, status(sheet, numbers, page), companion.dead ? kRed : kGold);
    static constexpr std::array<const char*, 3> kPages{ "Gear", "Skills", "Stats" };
    for (int index = 0; index < 3; ++index) {
        const auto button = page_button(index);
        const bool shown = int(page) == index;
        shade(framebuffer, button);
        frame_box(framebuffer, button, 1, shown ? kGold : Rgb{ 80, 70, 50 });
        auto label = std::string(kPages[std::size_t(index)]);
        if (Page(index) == Page::skills && companion.skill_points > 0) label += " +" + std::to_string(companion.skill_points);
        words(framebuffer, scene, button, label, shown || button.holds(mouse_x, mouse_y) ? kWhite : kGold);
    }
    const int over_x = held ? -1 : mouse_x, over_y = held ? -1 : mouse_y;   // no tooltips with an item in hand
    if (page == Page::stats) {                                  // it draws its own close button
        HirelingPanel screen;
        screen.close_down = close_down;
        screen.draw(framebuffer, scene, numbers, companion.name, companion.items, std::nullopt, over_x, over_y);
        return;
    }
    const auto draw_close = [&] {
        const auto& pal = scene.act_pal.entries().empty() ? scene.pal : scene.act_pal;
        const auto close = close_box(scene, page, tree_tab);
        if (scene.store_buttons.frames_per_direction() > 11) blit_sprite(framebuffer, scene.store_buttons.frame(0, close_down ? 11 : 10), pal, close.left, close.top);
    };
    if (page == Page::gear) {
        const auto layout = gear_layout(scene);
        const auto wearer = d2d::rules::companion_wearer(companion);
        KeptHover tip;                                          // over the close button, as the player's
        draw_inventory(framebuffer, scene, layout, companion.items, over_x, over_y, &wearer, nullptr, false, nullptr, false, &tip);
        gear_labels(framebuffer, scene, layout, wearer);
        draw_close();
        if (held) {
            if (const int slot = slot_at(layout, mouse_x, mouse_y); slot > 0) {
                const auto& box = layout.slots[std::size_t(slot)];
                tint(framebuffer, { box[0], box[1], box[2], box[3] },
                     !companion.dead && d2d::rules::companion_can_wear(scene.rules, companion, *held, slot, d2d::game::required_level(scene, *held, d2d::rules::kPaladinClass)));
            } else if (const auto [column, row] = cell_at(scene, layout, held, mouse_x, mouse_y); column >= 0) {
                const auto [width, height] = d2d::rules::item_size(scene.rules, held->code);
                std::optional<d2d::d2s::Item> tried = held;
                auto trial = companion;
                tint(framebuffer, { layout.grid_x + column * layout.box_w, layout.grid_y + row * layout.box_h, width * layout.box_w, height * layout.box_h },
                     d2d::rules::companion_stow(scene.rules, trial, tried, column, row));
            }
        }
        if (!tip.lines.empty()) draw_kept_hover(framebuffer, scene, tip);
        return;
    }
    d2d::d2s::Stats stats;
    stats.values[d2d::d2s::kSkillPts] = companion.skill_points;
    stats.values[d2d::d2s::kLevel] = companion.level;
    const auto own = d2d::rules::companion_stats(companion.level);
    const auto level_in = [](const auto& levels, int skill) {
        const int index = d2d::rules::companion_skill_index(skill);
        return index >= 0 ? int(levels[std::size_t(index)]) : 0;
    };
    const d2d::rules::CalcEnv env{ [&](int skill) { return level_in(companion.skills, skill); }, [&](int skill) { return level_in(sheet.levels, skill); },
                                   [](int) { return 0; }, companion.level, nullptr };
    SkillTreeTip tip;
    draw_skill_tree(framebuffer, scene, d2d::rules::kPaladinClass, tree_tab, companion.skills, stats, { own.str, 0, own.dex, 0 }, env, -1, over_x, over_y, panel_right(), &tip);
    // What he uses: his attack in gold, his aura in blue.
    const auto& list = scene.rules.class_skills[std::size_t(d2d::rules::kPaladinClass)];
    for (const auto& [pinned, colour] : { std::pair{ companion.pinned_skill, kGold }, std::pair{ companion.pinned_aura, kBlue } }) {
        const int index = d2d::rules::companion_skill_index(pinned);
        if (index < 0 || std::size_t(index) >= list.size() || list[std::size_t(index)].page != tree_tab) continue;
        const auto [icon_x, icon_y] = skill_icon_at(list[std::size_t(index)], panel_right());
        frame_box(framebuffer, { icon_x - 2, icon_y - 0x30 - 1, 0x30 + 4, 0x30 + 4 }, 2, colour);
    }
    draw_close();
    draw_skill_tree_tip(framebuffer, scene, tip);
}

}  // namespace d2d::client
