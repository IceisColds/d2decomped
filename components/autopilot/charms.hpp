// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <protocol.hpp>
#include <world.hpp>

#include <vector>

namespace d2d::autopilot {

// Whether the bags have a charm half (the big_stash option).
[[nodiscard]] bool charm_half(const d2d::game::World& world);
// Whether `item` is among the best charms by the cell that fit the acting hero's charm half: one in the bags, or a
// find that would be. False without a charm half.
[[nodiscard]] bool charm_carried(const d2d::game::World& world, const d2d::d2s::Item& item);
// A charm the autopilot may give and take: read, in the bags or the stash, and not put there by a person.
[[nodiscard]] bool loose_charm(const d2d::game::World& world, const d2d::d2s::Item& item);
// One move towards every charm of the acting hero lying in the charm half, onto `commands`; false when none is needed.
[[nodiscard]] bool settle_charm(const d2d::game::World& world, std::vector<d2d::game::Command>& commands);

}  // namespace d2d::autopilot
