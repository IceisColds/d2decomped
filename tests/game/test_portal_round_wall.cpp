// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A portal with a wall between is gone up to, round the wall (Brain::travel).
// The way into the Worldstone Chamber lies behind Baal's throne: from its side
// the leader was near enough in a straight line, asked for it, and stood
// against the throne till the game was started over.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <quests_act5.hpp>
#include <route.hpp>
#include <world.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

namespace {

void place(World::Player& player, float spot_x, float spot_y) {
    player.player.x = spot_x;
    player.player.y = spot_y;
    player.player.walking = false;
    player.player.path.clear();
    player.target_x = player.player.goal_x = spot_x;
    player.target_y = player.player.goal_y = spot_y;
}

}  // namespace

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    const auto make = [&](int cls, const char* name) {
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(4, "Leader"));
    auto& leader = world.lead();
    auto& stats = leader.character.stats.values;
    stats[d2d::d2s::kLevel] = 40;       // a new one goes and levels up first
    stats[d2d::d2s::kMaxLife] = stats[d2d::d2s::kLife] = 500 << 8;
    auto& bits = leader.character.header.quests[0];
    for (const int quest : { d2d::rules::SiegeQuest::kQuest, d2d::rules::RescueQuest::kQuest, d2d::rules::PrisonQuest::kQuest, d2d::rules::BetrayalQuest::kQuest, d2d::rules::RiteQuest::kQuest }) {
        d2d::rules::quest::set(bits, quest, 0);
        d2d::rules::quest::set(bits, quest, 13);
    }
    for (std::size_t index = 0; index < 39; ++index) leader.character.header.waypoints[0][index >> 3] |= std::uint8_t(1 << (index & 7));
    world.act5_join();
    const Level* throne = data->level(d2d::rules::EveQuest::kThrone);
    assert(throne);
    const auto portal = d2d::autopilot::placed_object(*throne, d2d::rules::EveQuest::kChamberPortal);
    assert(portal);
    const auto [portal_x, portal_y] = *portal;
    world.arrive(throne, portal_x, portal_y, "the throne");

    // The spot within reach in a straight line, a wall between, with the longest way round.
    float longest = 0, from_x = -1, from_y = -1;
    d2d::autopilot::PathFinder finder;
    for (int across = -12; across <= 12; ++across) {
        for (int down = -12; down <= 12; ++down) {
            const float spot_x = portal_x + float(across) / 5, spot_y = portal_y + float(down) / 5;
            const float off = std::hypot(spot_x - portal_x, spot_y - portal_y);
            if (off > 2.4f || off < 1.f || throne->unit_blocked(spot_x, spot_y)) continue;
            if (d2d::autopilot::clear_line(*throne, spot_x, spot_y, portal_x, portal_y, d2d::autopilot::kWalkMask)) continue;
            const auto path = finder.to_spot(*throne, spot_x, spot_y, portal_x, portal_y, 0.8f);
            const float around = float(path.points.size()) / 5;
            if (!path.reached || around <= longest) continue;
            longest = around;
            from_x = spot_x;
            from_y = spot_y;
        }
    }
    assert(from_x >= 0 && "no spot behind a wall by the portal");
    std::printf("portal %.1f,%.1f; from %.1f,%.1f, about %.1f cells round\n", double(portal_x), double(portal_y), double(from_x), double(from_y), double(longest));
    place(leader, from_x, from_y);
    world.eve.baal_gone_in();

    d2d::autopilot::Brain brain;
    brain.set_enabled(true);
    std::uint32_t now = 60 * kTickMs;
    constexpr int kLimit = 20 * 25;   // ticks: 20 seconds
    int through = -1;
    for (int tick = 0; tick < kLimit; ++tick, now += kTickMs) {
        if (world.level->id == d2d::rules::EveQuest::kChamber) { through = tick; break; }
        world.fight.monsters.clear();
        auto decision = brain.tick(d2d::autopilot::snapshot_from(world));
        std::vector<Order> orders;
        for (auto& command : decision.commands) orders.push_back({ leader.id, std::move(command) });
        world.tick(orders, now + kTickMs, now);
    }
    std::printf("%s: ", brain.status().objective.c_str());
    std::printf("through the portal after %d ticks (limit %d); level %d at %.1f,%.1f\n", through, kLimit, world.level->id, double(leader.player.x), double(leader.player.y));
    std::fflush(stdout);
    assert(through >= 0);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_portal_round_wall: %s\n", error.what());
    return 1;
}
