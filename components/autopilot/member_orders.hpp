// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "autopilot.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace d2d::autopilot {

struct MemberTask {
    int player = -1;
    bool keyboard = false;
    Brain brain;
    Fighter defense;
    Walker walker;
    const d2d::game::Level* destination = nullptr;
    float cell_x = 0, cell_y = 0;
};

// Pass the same roster and tick number on every level turn. Only the
// designated seat may invoke the walker. All present seats check safety.
void member_orders(d2d::game::World& world, std::span<MemberTask> tasks, std::uint64_t tick,
                   std::vector<d2d::game::Order>& orders, bool* shared = nullptr);

}  // namespace d2d::autopilot
