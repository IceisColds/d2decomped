// SPDX-License-Identifier: GPL-3.0-or-later
// The Paladin companion's panel, in the Hireling screen's place: a page with
// what he wears and carries, his skill tree and his numbers, each in the
// original art (the Paladin's inventory and tree, the Hireling screen).
#pragma once

#include "game_api.hpp"
#include "render/canvas.hpp"
#include "scene.hpp"
#include "ui.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace d2d::client {

struct CompanionAsk {
    enum class Kind { none, close, merc_item, bag, skill, pin } kind = Kind::none;
    int slot = 0, column = 0, row = 0, skill = 0;      // skill: the class skill's index (skill), its Skills.txt id (pin)
};

struct CompanionPanel {
    enum class Page { gear, skills, stats } page = Page::gear;
    int tree_tab = 1;                                  // 1..3, as the player's tree
    bool close_down = false;
    CompanionAsk input(const Scene& scene, const Mouse& mouse, const std::optional<d2d::d2s::Item>& held, const View::CompanionSheet& sheet);
    void draw(const Canvas& framebuffer, const Scene& scene, const View::CompanionSheet& sheet, const View::MercSheet& numbers,
              const std::optional<d2d::d2s::Item>& held, int mouse_x, int mouse_y) const;
    // Over the panel, its page buttons or its line of text: the click isn't the world's.
    [[nodiscard]] static bool covers(int mouse_x, int mouse_y);
};

}  // namespace d2d::client
