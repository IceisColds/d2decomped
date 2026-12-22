// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <world.hpp>

namespace d2d::autopilot {

// Give the acting follower one spare before it decides whether to resupply: another follower's,
// or with `from_leader` the leader's.
[[nodiscard]] bool share_potion(d2d::game::World& world, bool from_leader = false);

// The leader lends a follower short of potions and gold what a trip for some costs, and keeps
// as much for itself. One follower a call; whether it did.
bool share_gold(d2d::game::World& world);

}  // namespace d2d::autopilot
