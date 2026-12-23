// SPDX-License-Identifier: GPL-3.0-or-later
// The Horadric Cube for the offline party: spare runes into the ones its runewords lack, crafted and
// magic gear out of loot nobody wears. docs/autopilot.md.
#pragma once

#include <world.hpp>

#include <vector>

namespace d2d::autopilot {

// Whether `item` is the party's one part so far for a polearm a mercenary lacks: a kris, a diamond of any grade, a
// plain staff or belt. False without the Cube, or once the mercenary has a weapon of worth.
[[nodiscard]] bool polearm_part(const d2d::game::World& world, const d2d::d2s::Item& item);
// Whether `item` is the party's one chipped topaz or amethyst, to cube Thul and Amn up to the Sol its Insight waits for.
[[nodiscard]] bool sol_gem(const d2d::game::World& world, const d2d::d2s::Item& item);
// Whether `item` is the polearm the Cube makes of those: magic, with the prefix the recipe gives.
[[nodiscard]] bool cube_polearm(const d2d::game::World& world, const d2d::d2s::Item& item);
// In town, the leader acting with an empty Cube: a recipe's parts brought into it from the party's bags and the stash,
// and the orders that transmute them and take out what's made. Empty: nothing worth making. Before that, a ring, amulet
// or crafted piece in the leader's bags goes to the follower it improves more than the leader, and the polearm to the
// mercenary it's for.
[[nodiscard]] std::vector<d2d::game::Command> use_cube(d2d::game::World& world);

}  // namespace d2d::autopilot
