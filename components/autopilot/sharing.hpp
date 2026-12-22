// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <world.hpp>

namespace d2d::autopilot {

// Give the acting follower one spare before it decides whether to resupply.
[[nodiscard]] bool share_potion(d2d::game::World& world);

}  // namespace d2d::autopilot
