// SPDX-License-Identifier: GPL-3.0-or-later
// The offline party's followers and their own mercenaries. docs/autopilot.md.
#pragma once

#include <protocol.hpp>
#include <world.hpp>

#include <optional>

namespace d2d::autopilot {

// The acting follower's order to the act's hire NPC, in town: its dead mercenary back or one taken on, with
// gold to spare over its potions, repairs and gear. Nothing to do, or the NPC isn't on the map yet: none.
[[nodiscard]] std::optional<d2d::game::Command> mercenary_deal(d2d::game::World& world);
// The same, only when the follower stands by the NPC.
[[nodiscard]] std::optional<d2d::game::Command> own_mercenary(d2d::game::World& world);
// Whether a follower on its feet has a deal to make: the leader takes the party there.
[[nodiscard]] bool party_wants_mercenary(d2d::game::World& world);

}  // namespace d2d::autopilot
