// SPDX-License-Identifier: GPL-3.0-or-later
// coop_hud.cpp: the classic HUD hides for couch co-op, not for an offline
// party follower or a LAN joiner (coop_hud.hpp).
#include "session/coop_hud.hpp"

#include <world.hpp>

namespace d2d::client {

auto coop_hud_hidden(bool net_game, const d2d::game::World& world) -> bool {
    if (net_game) return false;
    int seats = 0;
    for (const auto& player : world.players) {
        if (!player || player->own_screen || player->offline_follower) continue;
        ++seats;
    }
    return seats > 1;
}

}  // namespace d2d::client
