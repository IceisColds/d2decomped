// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot.hpp"

#include <world.hpp>

#include <optional>

namespace d2d::autopilot {

// Called on the active level, before consuming its orders. Never swap the
// map from under a simulation turn, or infer leadership from a local front.
std::optional<Decision> Brain::tick_for(d2d::game::World& world, int player_id, Driver driver) {
    if (!world.actor || !world.level || world.players.empty()) return std::nullopt;
    auto* player = world.player_by_id(player_id);
    if (!player || player->own_screen || !world.here(*player) || world.level_of(*player) != world.level) return std::nullopt;
    if (driver != Driver::independent && (world.split_levels || player != &world.lead())) return std::nullopt;
    struct Restore {
        d2d::game::World& world;
        d2d::game::World::Player& previous;
        ~Restore() { world.act_as(previous); }
    } restore{ world, *world.actor };
    world.act_as(*player);
    if (driver == Driver::party) return tick_party(world);
    return decide(snapshot_from(world), driver == Driver::independent);
}

}  // namespace d2d::autopilot
