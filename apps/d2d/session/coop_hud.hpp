// SPDX-License-Identifier: GPL-3.0-or-later
// Whether local co-op hides the classic HUD (orbs, belt, skills, mini-panel).
// Apart from ClientSession so a test can run the rule on a player list.
#pragma once

#include <string>
#include <vector>

namespace d2d::game {
struct World;
}

namespace d2d::client {

// Two pad players or more at this screen hide the classic bar
// (docs/design/local-coop.md). A LAN joiner plays on their own machine
// (World::Player::own_screen). An offline party follower is a bot on the
// leader's screen (World::Player::offline_follower): the leader keeps the bar.
// A joined net game keeps it too.
[[nodiscard]] bool coop_hud_hidden(bool net_game, const d2d::game::World& world);

// The offline party's heroes other than the leader, for the portraits.
struct PartyPortrait {
    int cls = 0, life = 0;                 // life in percent, 0 only when dead
    std::string name, area;
};
[[nodiscard]] std::vector<PartyPortrait> party_portraits(const d2d::game::World& world, const char* activity = "");

}  // namespace d2d::client
