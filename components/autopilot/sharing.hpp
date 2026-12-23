// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <world.hpp>

#include <cstdint>

namespace d2d::autopilot {

// Give the acting follower one spare before it decides whether to resupply: another follower's,
// or with `from_leader` the leader's.
[[nodiscard]] bool share_potion(d2d::game::World& world, bool from_leader = false);

// The leader lends a follower short of potions and gold what a trip for some costs, and keeps
// as much for itself. One follower a call; whether it did.
bool share_gold(d2d::game::World& world);

// What a trip to town for potions costs, by the purse's level.
[[nodiscard]] std::int64_t trip_cost(const d2d::d2s::Stats& purse);
// The gold the acting hero carries over a trip's worth, for the stash: 0 if it isn't worth the walk.
[[nodiscard]] std::int64_t spare_gold(const d2d::game::World& world);
// Whether anyone in the party carries some.
[[nodiscard]] bool party_spare_gold(d2d::game::World& world);
// The party's gold, stashes included, for each hero in it.
[[nodiscard]] std::int64_t gold_each(const d2d::game::World& world);

}  // namespace d2d::autopilot
