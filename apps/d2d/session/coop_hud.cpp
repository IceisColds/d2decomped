// SPDX-License-Identifier: GPL-3.0-or-later
// coop_hud.cpp: the classic HUD hides for couch co-op, not for an offline
// party follower or a LAN joiner (coop_hud.hpp).
#include "session/coop_hud.hpp"

#include <level.hpp>
#include <world.hpp>

#include <algorithm>
#include <cstdint>
#include <utility>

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

auto party_portraits(const d2d::game::World& world, const char* activity) -> std::vector<PartyPortrait> {
    std::vector<PartyPortrait> shown;
    for (const auto& player : world.players) {
        if (!player || !player->offline_follower) continue;
        const auto& hero = player->character;
        const std::int64_t life = hero.stats.fixed(d2d::d2s::kLife), most = std::max<std::int64_t>(hero.stats.fixed(d2d::d2s::kMaxLife), 1);
        const bool dead = player->ghost || player->body || life <= 0;
        const auto* area = world.level_of(*player);
        std::string caption;
        if (world.split_levels && world.runner_id == player->id && *activity)
            caption = hero.name + " - " + activity;
        if (area && area != world.level) {
            if (!caption.empty()) caption += " - ";
            caption += area->name;
        }
        shown.push_back({ hero.character_class, dead ? 0 : int(std::clamp<std::int64_t>(life * 100 / most, 1, 100)), hero.name,
                          std::move(caption) });
    }
    return shown;
}

}  // namespace d2d::client
