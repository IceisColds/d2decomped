// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "world.hpp"

namespace d2d::game {

// LAN never seats offline followers. The intersection is a local traveller
// who keeps their ordinary character store and shared stash eligibility.
inline bool travels_alone(const World& world, const World::Player& player) {
    return player.own_screen || (world.split_levels && player.offline_follower
        && (world.runner_id < 0 || world.runner_id == player.id));
}

}  // namespace d2d::game
