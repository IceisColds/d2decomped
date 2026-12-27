// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <world.hpp>

#include <cstdint>

namespace d2d::autopilot {

// Give the acting follower one spare before it decides whether to resupply: another follower's,
// or with `from_leader` the leader's.
[[nodiscard]] bool share_potion(d2d::game::World& world, bool from_leader = false);

// Whether the hero is the autopilot's to give and take gear, here and with an empty hand.
[[nodiscard]] bool shares_gear(const d2d::game::World& world, const d2d::game::World::Player& hero);
// Armor, a weapon, a ring or an amulet, magic or better, that lies in a bag or the stash.
[[nodiscard]] bool loose_gear(const d2d::game::World& world, const d2d::d2s::Item& item);
// In town: what its finder has no use for, the leader's stash too, goes to whoever in the party it improves most.
// Whether anything did.
bool share_gear(d2d::game::World& world);

// Magic or rare gear in a party leader's stash that helps nobody, for a shop; -1 none. A person's stash isn't looked at.
[[nodiscard]] int stash_junk(d2d::game::World& world);

// The leader lends a follower short of potions and gold what a trip for some costs, and keeps
// as much for itself. One follower a call; whether it did.
bool share_gold(d2d::game::World& world);

// What the followers have over a trip's worth of gold each, together.
[[nodiscard]] std::int64_t party_spare(const d2d::game::World& world);
// In town: the followers chip in what they have over a trip's worth, the richest first, till the leader has `wanted`.
// Nothing if it isn't enough together. Whether the leader has it.
bool pool_gold(d2d::game::World& world, std::int64_t wanted);

// What a trip to town for potions costs, by the purse's level.
[[nodiscard]] std::int64_t trip_cost(const d2d::d2s::Stats& purse);
// The gold the acting hero carries over a trip's worth, for the stash: 0 if it isn't worth the walk.
[[nodiscard]] std::int64_t spare_gold(const d2d::game::World& world);
// Whether anyone in the party carries some.
[[nodiscard]] bool party_spare_gold(d2d::game::World& world);
// The party's gold, stashes included, for each hero in it.
[[nodiscard]] std::int64_t gold_each(const d2d::game::World& world);
// What a vendor would give for the loot in the party's bags that's only there to be sold.
[[nodiscard]] std::int64_t loot_worth(d2d::game::World& world);
// What the healing potions the party has under half of cost, by the level, and a casting leader's mana potions.
[[nodiscard]] std::int64_t supplies_cost(d2d::game::World& world);
// In town: whoever can spare it pays for the healing potions a follower lacks. One gift a call; whether there was one.
bool share_supplies(d2d::game::World& world);

}  // namespace d2d::autopilot
