// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// test-sources: apps/d2d/session/coop_hud.cpp
// test-includes: apps/d2d
// The classic HUD hides only for couch co-op (ClientSession::coop_hud_hidden).
// An offline party follower (World::Player::offline_follower) shares the
// leader's screen, so joining one used to count as a second pad player and
// drop the life and mana orbs and the bottom bar. A LAN joiner (own_screen)
// already left the bar up. The followers get portraits with their life: with the
// bar back, co-op's own were gone and nobody's life showed. A rule over the player list: made-up data
// (test_data.hpp), no game files.
#include "session/coop_hud.hpp"
#include "test_data.hpp"

#include <level.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdio>
#include <exception>
#include <memory>

using namespace d2d::game;

int main() try {
    d2d::test::TestData fixture;
    World world(&fixture.data, -1, -1);
    assert(!d2d::client::coop_hud_hidden(false, world));   // the leader alone

    // An offline party follower: two players on the screen, the leader's bar stays.
    world.players.push_back(std::make_unique<World::Player>());
    world.players.back()->offline_follower = true;
    std::printf("leader + offline follower: %zu players, hud hidden %d\n", world.players.size(),
                int(d2d::client::coop_hud_hidden(false, world)));
    assert(world.screen_players() == 2);
    assert(!d2d::client::coop_hud_hidden(false, world));

    // Their portraits: name, class and life, a sliver left still shows, 0 only when dead. Not the leader's own.
    auto& follower = *world.players.back();
    follower.character.name = "Nox";
    follower.character.character_class = d2d::d2s::kNecromancer;
    follower.character.stats.values[d2d::d2s::kMaxLife] = 1000 << 8;
    const auto shown_life = [&](int points) {
        follower.character.stats.values[d2d::d2s::kLife] = points << 8;
        const auto shown = d2d::client::party_portraits(world);
        assert(shown.size() == 1 && shown.front().name == "Nox" && shown.front().cls == d2d::d2s::kNecromancer);
        return shown.front().life;
    };
    assert(shown_life(1000) == 100 && shown_life(250) == 25 && shown_life(1) == 1 && shown_life(0) == 0);
    follower.ghost = true;
    assert(shown_life(1000) == 0);
    follower.ghost = false;

    Level field;
    field.name = "Black Marsh";
    world.level = &fixture.data.town;
    world.split_levels = true;
    follower.on_level = &field;
    assert(d2d::client::party_portraits(world).front().area == "Black Marsh");
    follower.id = world.runner_id = 2;
    assert(d2d::client::party_portraits(world, "Hunting the Countess").front().area == "Nox - Hunting the Countess - Black Marsh");
    follower.on_level = world.level;
    assert(d2d::client::party_portraits(world, "Making room").front().area == "Nox - Making room");
    world.runner_id = 3;
    assert(d2d::client::party_portraits(world, "Repairing").front().area.empty());
    assert(d2d::client::party_portraits(world).front().area.empty());
    world.split_levels = false;

    // A LAN joiner still leaves the host's bar up.
    world.players.push_back(std::make_unique<World::Player>());
    world.players.back()->own_screen = true;
    assert(!d2d::client::coop_hud_hidden(false, world));

    // A pad partner shares the screen: couch co-op hides the classic bar.
    world.players.push_back(std::make_unique<World::Player>());
    assert(d2d::client::party_portraits(world).size() == 1);
    assert(d2d::client::coop_hud_hidden(false, world));
    assert(!d2d::client::coop_hud_hidden(true, world));    // a joined net game keeps it

    std::printf("OK: an offline follower leaves the classic HUD up\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_offline_party_hud: %s\n", error.what());
    return 1;
}
