// SPDX-License-Identifier: GPL-3.0-or-later
// Definitions for panels/companion.hpp.
#include "panels/companion.hpp"

#include "common.hpp"
#include "game_api.hpp"
#include "scene.hpp"
#include "ui.hpp"

#include <companion/companion.hpp>
#include <d2s_items.hpp>
#include <font.hpp>
#include <palette.hpp>

#include <algorithm>
#include <array>
#include <string>

namespace d2d::client {

namespace {

constexpr int kLeft = 0x50, kTop = 0x3c;
constexpr int kCloseX = kLeft + 0x110, kCloseBottom = int(kScreenHeight) - 0x3f - kTop;
constexpr int kSlot = 28;
constexpr std::array<std::pair<int, int>, 11> kSlotAt{ { { 0, 0 }, { 78, 8 }, { 118, 48 }, { 78, 48 }, { 28, 48 }, { 128, 48 },
                                                       { 28, 88 }, { 128, 88 }, { 78, 88 }, { 78, 128 }, { 28, 128 } } };

int mode_of(std::string_view mode) {
    if (mode == "WL") return kModeWL;
    if (mode == "RN") return kModeRN;
    if (mode == "A1") return kModeA1;
    if (mode == "GH") return kModeGH;
    if (mode == "DT" || mode == "DD") return kModeDT;
    return kModeNU;
}

void fill(std::vector<std::uint8_t>& framebuffer, int left, int top, int width, int height, std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
    for (int y = std::max(top, 0); y < std::min(top + height, int(kScreenHeight)); ++y)
        for (int x = std::max(left, 0); x < std::min(left + width, int(kScreenWidth)); ++x) {
            auto* pixel = &framebuffer[(std::size_t(y) * kScreenWidth + std::size_t(x)) * 4];
            pixel[0] = red; pixel[1] = green; pixel[2] = blue; pixel[3] = 255;
        }
}

}  // namespace

CompanionAsk CompanionPanel::input(const Scene& scene, const Mouse& mouse, bool holding, const View::CompanionSheet& sheet) {
    CompanionAsk ask;
    const bool on_close = mouse.x >= kCloseX && mouse.x <= kCloseX + 0x20 && mouse.y >= kCloseBottom - 0x20 && mouse.y <= kCloseBottom;
    if (mouse.press_this_frame && on_close) { close_down = true; return ask; }
    if (mouse.release_this_frame && close_down) {
        close_down = false;
        if (on_close) { open = false; ask.kind = CompanionAsk::Kind::close; }
        return ask;
    }
    if (!mouse.press_this_frame) return ask;
    for (int tab_index = 0; tab_index < 4; ++tab_index) {
        const int tab_x = kLeft + 8 + tab_index * 70, tab_y = kTop + 8;
        if (mouse.x >= tab_x && mouse.x < tab_x + 66 && mouse.y >= tab_y && mouse.y < tab_y + 16) {
            tab = tab_index;
            return ask;
        }
    }
    if (tab == 0) {
        for (int slot = 1; slot <= 10; ++slot) {
            const int box_x = kLeft + kSlotAt[std::size_t(slot)].first, box_y = kTop + 28 + kSlotAt[std::size_t(slot)].second;
            if (mouse.x >= box_x && mouse.x < box_x + kSlot && mouse.y >= box_y && mouse.y < box_y + kSlot) {
                ask.kind = CompanionAsk::Kind::merc_item;
                ask.slot = holding ? 0 : slot;
                if (holding) ask.slot = slot;          // give into this slot
                return ask;
            }
        }
        const int bag_x = kLeft + 8, bag_y = kTop + 200;
        if (mouse.x >= bag_x && mouse.x < bag_x + d2d::rules::kCompanionBagCols * 18 && mouse.y >= bag_y && mouse.y < bag_y + d2d::rules::kCompanionBagRows * 18) {
            ask.kind = CompanionAsk::Kind::bag;
            ask.column = (mouse.x - bag_x) / 18;
            ask.row = (mouse.y - bag_y) / 18;
            return ask;
        }
        return ask;
    }
    const int page = tab;                              // 1 combat, 2 offensive, 3 defensive
    const auto& skills = scene.rules.class_skills[d2d::rules::kPaladinClass];
    int shown = 0;
    for (std::size_t index = 0; index < skills.size() && index < std::size_t(d2d::rules::kCompanionSkillCount); ++index) {
        if (skills[index].page != page && !(skills.empty())) {
            if (!skills.empty() && skills[index].page != 0 && skills[index].page != page) continue;
        }
        if (!skills.empty() && skills[index].page != 0 && skills[index].page != page) continue;
        if (skills.empty()) {
            if (int(index) / 10 + 1 != page) continue;
        }
        const int row_y = kTop + 36 + shown * 18;
        const int plus_x = kLeft + 200;
        if (mouse.x >= plus_x && mouse.x < plus_x + 16 && mouse.y >= row_y && mouse.y < row_y + 16) {
            ask.kind = CompanionAsk::Kind::skill;
            ask.skill = int(index);
            return ask;
        }
        if (mouse.x >= kLeft + 8 && mouse.x < plus_x && mouse.y >= row_y && mouse.y < row_y + 16) {
            ask.kind = CompanionAsk::Kind::pin;
            ask.skill = d2d::rules::companion_skill_id(scene.rules, int(index));
            ask.aura = page != 1;
            return ask;
        }
        ++shown;
        if (shown >= 10) break;
    }
    static_cast<void>(sheet);
    return ask;
}

void CompanionPanel::draw(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const View::CompanionSheet& sheet,
                          const std::optional<d2d::d2s::Item>& held, int mouse_x, int mouse_y) const {
    const auto& pal = scene.act_pal.entries().empty() ? scene.pal : scene.act_pal;
    fill(framebuffer, kLeft, kTop, 320, 432, 16, 12, 8);
    const auto& font = scene.font_small.line_height() > 0 ? scene.font_small : scene.font;
    static constexpr std::array<const char*, 4> kTabs{ "Gear", "Combat", "Offense", "Defense" };
    for (int tab_index = 0; tab_index < 4; ++tab_index) {
        const int tab_x = kLeft + 8 + tab_index * 70;
        fill(framebuffer, tab_x, kTop + 8, 66, 16, tab == tab_index ? 80 : 40, 60, 30);
        font.draw(framebuffer, kScreenWidth, kScreenHeight, pal, tab_x + 4, kTop + 10, kTabs[std::size_t(tab_index)]);
    }
    font.draw(framebuffer, kScreenWidth, kScreenHeight, pal, kLeft + 8, kTop + 430 - 20,
              sheet.companion.dead ? "Paladin (dead: revive at a merc NPC)" : sheet.companion.name);
    if (tab == 0) {
        for (int slot = 1; slot <= 10; ++slot) {
            const int box_x = kLeft + kSlotAt[std::size_t(slot)].first, box_y = kTop + 28 + kSlotAt[std::size_t(slot)].second;
            fill(framebuffer, box_x, box_y, kSlot, kSlot, 30, 24, 16);
        }
        for (const auto& item : sheet.companion.items) {
            if (item.location != d2d::d2s::item_location::kEquipped || item.slot < 1 || item.slot > 10) continue;
            const int box_x = kLeft + kSlotAt[std::size_t(item.slot)].first, box_y = kTop + 28 + kSlotAt[std::size_t(item.slot)].second;
            if (const auto* sprite = scene.item_sprite(item); sprite && sprite->frames_per_direction() > 0) {
                const auto& frame = sprite->frame(0, 0);
                blit_sprite(framebuffer, frame, scene.item_pal(item, pal), box_x + (kSlot - int(frame.width)) / 2, box_y + (kSlot - int(frame.height)) / 2);
            } else {
                font.draw(framebuffer, kScreenWidth, kScreenHeight, pal, box_x + 2, box_y + 8, item.code);
            }
        }
        const int bag_x = kLeft + 8, bag_y = kTop + 200;
        for (int row = 0; row < d2d::rules::kCompanionBagRows; ++row)
            for (int column = 0; column < d2d::rules::kCompanionBagCols; ++column)
                fill(framebuffer, bag_x + column * 18, bag_y + row * 18, 17, 17, 24, 20, 14);
        for (const auto& item : sheet.companion.items) {
            if (item.location != d2d::d2s::item_location::kStored) continue;
            const int box_x = bag_x + item.column * 18, box_y = bag_y + item.row * 18;
            if (const auto* sprite = scene.item_sprite(item); sprite && sprite->frames_per_direction() > 0) {
                const auto& frame = sprite->frame(0, 0);
                blit_sprite(framebuffer, frame, scene.item_pal(item, pal), box_x, box_y);
            } else {
                font.draw(framebuffer, kScreenWidth, kScreenHeight, pal, box_x, box_y, item.code);
            }
        }
        const auto stats = d2d::rules::companion_stats(sheet.companion);
        font.draw(framebuffer, kScreenWidth, kScreenHeight, pal, kLeft + 170, kTop + 36,
                  "Lv " + std::to_string(stats.level) + "  Life " + std::to_string(sheet.companion.life));
        font.draw(framebuffer, kScreenWidth, kScreenHeight, pal, kLeft + 170, kTop + 52,
                  "Pts " + std::to_string(sheet.companion.skill_points));
    } else {
        const int page = tab;
        const auto& skills = scene.rules.class_skills[d2d::rules::kPaladinClass];
        int shown = 0;
        const int count = skills.empty() ? d2d::rules::kCompanionSkillCount : int(skills.size());
        for (int index = 0; index < count && index < d2d::rules::kCompanionSkillCount; ++index) {
            if (!skills.empty() && skills[std::size_t(index)].page != 0 && skills[std::size_t(index)].page != page) continue;
            if (skills.empty() && index / 10 + 1 != page) continue;
            const int row_y = kTop + 36 + shown * 18;
            const int id = d2d::rules::companion_skill_id(scene.rules, index);
            const bool pinned = sheet.companion.pinned_skill == id || sheet.companion.pinned_aura == id;
            std::string label = skills.empty() ? ("Skill " + std::to_string(id)) : skills[std::size_t(index)].name;
            label += "  " + std::to_string(int(sheet.companion.skills[std::size_t(index)]));
            if (pinned) label += " *";
            font.draw(framebuffer, kScreenWidth, kScreenHeight, pal, kLeft + 8, row_y, label);
            fill(framebuffer, kLeft + 200, row_y, 16, 16, 70, 50, 20);
            font.draw(framebuffer, kScreenWidth, kScreenHeight, pal, kLeft + 204, row_y, "+");
            ++shown;
            if (shown >= 10) break;
        }
        font.draw(framebuffer, kScreenWidth, kScreenHeight, pal, kLeft + 8, kTop + 230, "Click a skill to pin it. + spends a point.");
    }
    fill(framebuffer, kCloseX, kCloseBottom - 0x20, 0x20, 0x20, 90, 30, 20);
    static_cast<void>(held);
    static_cast<void>(mouse_x);
    static_cast<void>(mouse_y);
    static_cast<void>(mode_of);
}

}  // namespace d2d::client
