// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "world.hpp"

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace d2d::game {

// Each split area gets its own order buffer, after its players and map are active.
// The ordinary World::tick path supplies no planner.
using TurnPlanner = std::function<void(std::vector<Order>&)>;
void tick_planned(World& world, std::span<const Order> orders, std::uint32_t now_ms,
                  std::uint32_t last_ms, const TurnPlanner& plan);

}  // namespace d2d::game
