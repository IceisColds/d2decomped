// SPDX-License-Identifier: GPL-3.0-or-later
// Where the leader's finds go that nobody wears yet, and back: its stash and, with the shared stash open, tabs of the
// autopilot's own there. docs/autopilot.md.
#pragma once

#include <world.hpp>

#include <vector>

namespace d2d::autopilot {

// Whether the leader the autopilot plays has the shared stash open.
[[nodiscard]] bool shares_out(const d2d::game::World& world);
// Whether a find to keep goes there: a set's, a unique, an elite base, or whatever the leader's stash has no room for.
[[nodiscard]] bool surplus(const d2d::game::World& world, const d2d::d2s::Item& item);
// The orders that send it from the bags: a rune or a gem to its pile, the rest to the first tab named kSurplusTab
// with room, else a new one.
inline constexpr const char* kSurplusTab = "Autopilot";
[[nodiscard]] std::vector<d2d::game::Command> send_surplus(const d2d::game::World& world, const d2d::d2s::Item& item);

// A piece in the leader's stash the leader would wear by now, or in those tabs that anyone in the party would, and the
// orders that bring it into the leader's bags; -1 none.
struct Fetch { int item = -1; std::vector<d2d::game::Command> orders; };
[[nodiscard]] Fetch grown_into(d2d::game::World& world);

}  // namespace d2d::autopilot
