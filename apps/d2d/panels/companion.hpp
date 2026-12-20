// SPDX-License-Identifier: GPL-3.0-or-later
// The Paladin companion's hireling panel: full gear, backpack, 3-tab skill tree.
#pragma once

#include "game_api.hpp"
#include "scene.hpp"
#include "ui.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace d2d::client {

struct CompanionAsk {
    enum class Kind { none, close, merc_item, bag, skill, pin } kind = Kind::none;
    int slot = 0, column = 0, row = 0, skill = 0;
    bool aura = false;
};

struct CompanionPanel {
    bool open = false;
    bool close_down = false;
    int tab = 0;                                   // 0 gear, 1 combat, 2 offensive, 3 defensive
    CompanionAsk input(const Scene& scene, const Mouse& mouse, bool holding, const View::CompanionSheet& sheet);
    void draw(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const View::CompanionSheet& sheet,
              const std::optional<d2d::d2s::Item>& held, int mouse_x, int mouse_y) const;
};

}  // namespace d2d::client
