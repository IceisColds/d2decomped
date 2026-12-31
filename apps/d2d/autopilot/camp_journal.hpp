// SPDX-License-Identifier: GPL-3.0-or-later
// The Camp reads this snapshot while the game is paused.
#pragma once

#include "autopilot/memories.hpp"
#include "autopilot/party_meter.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace d2d::client::camp {
struct Journal {
    struct Line { std::string text; bool gold; };
    static constexpr std::size_t kRows = 10;
    std::vector<Line> lines;
    std::size_t page = 0;
    bool shown = false;
    void select(const living::LifeStory& story, const autopilot_ui::PartyCareer& hall);
    [[nodiscard]] std::size_t pages() const { return lines.empty() ? 1 : 1 + (lines.size() - 1) / kRows; }
};
}  // namespace d2d::client::camp
