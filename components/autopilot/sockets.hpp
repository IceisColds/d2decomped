// SPDX-License-Identifier: GPL-3.0-or-later
// Spare runes, jewels and gems into the empty sockets of what the offline party wears. docs/autopilot.md.
#pragma once

#include <world.hpp>

#include <vector>

namespace d2d::autopilot {

// In town, from Nightmare on: the orders that set the party's best spare filler in a socket of the acting hero's gear,
// one at a time, brought over from whoever carries it; empty with none to set.
[[nodiscard]] std::vector<d2d::game::Command> fill_socket(d2d::game::World& world);

}  // namespace d2d::autopilot
