// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include "stash_fixture.hpp"

#include <autopilot.hpp>
#include <character_store.hpp>
#include <countess_trip.hpp>
#include <d2s.hpp>
#include <d2s_items.hpp>
#include <gamedata_load.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <quests.hpp>
#include <world/split_save.hpp>
#include <world/turn_planner.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

namespace {
using namespace d2d::game;
using namespace d2d::autopilot;
namespace ids = d2d::rules::level_ids;
namespace save = d2d::d2s;

bool play(const char* root, const char* patch, int seed) {
    auto data = load_game_data(root, patch, seed);
    if (!data || !data->item_tables) throw std::runtime_error("data");
    set_map_seed(*data, seed, 0);
    d2d::test::StashFolder folder("test_countess_trip");
    const CharacterStore store{ .dir = folder.dir, .tables = &*data->item_tables };
    d2d::rules::Rng random(seed);
    const auto create = [&](const char* name) {
        auto fresh = new_character(*data, save::kSorceress, name, false, true, random);
        auto& stats = fresh.stats;
        fresh.header.level = 48;
        stats.values[save::kLevel] = 48;
        stats.values[save::kExp] = data->exp_next.at(47);
        stats.values[save::kLife] = stats.values[save::kMaxLife] = 600 * 256;
        stats.values[save::kMana] = stats.values[save::kMaxMana] = 750 * 256;
        stats.values[save::kStamina] = stats.values[save::kMaxStamina] = 300 * 256;
        const auto& spells = data->skills.class_ids.at(save::kSorceress);
        const auto learn = [&](const char* spell, int rank) {
            const auto index = std::ranges::find(spells, data->skills.by_name.at(spell)) - spells.begin();
            stats.skills.at(std::size_t(index)) = std::uint8_t(rank);
        };
        learn("Fire Bolt", 16);
        learn("Fire Ball", 20);
        learn("Warmth", 10);
        const int lamp = waypoint_index(*data, ids::kBlackMarsh);
        if (lamp < 0) throw std::runtime_error("waypoint");
        fresh.header.waypoints[0][0] |= 1;
        fresh.header.waypoints[0].at(lamp / 8) |= std::uint8_t(1 << (lamp % 8));
        if (const auto failure = store.save(fresh.header, stats, fresh.items); !failure.empty()) throw std::runtime_error(failure);
        auto read = store.load(name, *data);
        if (!read) throw std::runtime_error(read.error());
        return std::move(*read);
    };
    World world(&*data, -1, -1);
    world.characters = &store;
    world.enter(create("Alex"));
    auto& runner = world.join(create("Ember"));
    auto& escort = world.join(create("Kira"));
    auto& leader = world.lead();
    runner.offline_follower = escort.offline_follower = true;
    world.split_levels = true;
    world.runner_id = runner.id;
    Brain brain, follower;
    brain.set_enabled(true);
    CountessTrip trip;
    trip.runner = runner.id;
    int waypoints = 0, portal = 0, attacks = 0, moves = 0, assists = 0, previous = 0;
    const auto origin = leader.player.x;
    const auto start = std::chrono::steady_clock::now();
    for (int frame = 0; frame < 16000 && !trip.finished(); ++frame) {
        const auto now = std::uint32_t(50000 + kTickMs * frame);
        std::vector<Order> manual;
        if (frame % 150 == 0) manual.push_back({ leader.id, cmd::Move{ float(origin) + (frame % 300 ? 4.f : -4.f), float(leader.player.y), true } });
        tick_planned(world, manual, now + kTickMs, now, [&](std::vector<Order>& orders) {
            if (world.here(runner)) trip.tick(world, brain, false, orders);
            if (world.here(leader)) follower.assist(world, escort, orders);
            for (const auto& order : orders) {
                if (order.player == leader.id) throw std::runtime_error("keyboard order");
                if (order.player == escort.id) { ++assists; continue; }
                waypoints += std::holds_alternative<cmd::Waypoint>(order.command);
                attacks += std::holds_alternative<cmd::UseSkill>(order.command);
                moves += std::holds_alternative<cmd::Move>(order.command);
                if (const auto* use = std::get_if<cmd::Interact>(&order.command); use && use->npc == -2000 - int(runner.portal_pair)) ++portal;
            }
        });
        if (runner.on_level->id != previous || frame % 1000 == 0) {
            previous = runner.on_level->id;
            std::printf("STEP %d %d area %d at %.1f %.1f stage %d casts %d moves %d %s\n", seed, frame, previous,
                        double(runner.player.x), double(runner.player.y), int(trip.stage), attacks, moves, trip.reason.c_str());
        }
        if (world.actor != &leader || world.level != &data->town || leader.autopiloted) throw std::runtime_error("leader displaced");
    }
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    const bool credit = d2d::rules::quest::bit(leader.character.header.quests[0], d2d::rules::TowerQuest::kQuest, 0);
    std::printf("TRIP,%d,%d,%.3f,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%s\n", seed, trip.ticks, wall, trip.deaths, previous,
                waypoints, moves, attacks, int(trip.killed), portal, trip.stashed, assists, int(credit), int(trip.stage), trip.reason.c_str());
    if (const auto error = save_split_party(world); !error.empty()) throw std::runtime_error(error);
    const auto checked = store.load("Ember", *data);
    const auto captain = store.load("Alex", *data);
    if (!checked || !captain) throw std::runtime_error("reload");
    const auto stash_count = std::ranges::count_if(checked->items, [](const auto& item) {
        return item.location == save::item_location::kStored && item.panel == save::item_panel::kStash;
    });
    if (stash_count != trip.stashed || !credit || !d2d::rules::quest::bit(captain->header.quests[0], d2d::rules::TowerQuest::kQuest, 0))
        throw std::runtime_error("stash or party quest mismatch");
    return trip.stage == CountessTrip::Stage::done && waypoints && moves && attacks && trip.killed && portal && trip.stashed && assists
        && runner.on_level == &data->town && !runner.held;
}
}  // namespace

int main() try {
    const auto* root = std::getenv("D2_MPQ_DIR");
    const auto* patch = std::getenv("D2_PATCH_INSTALLER");
    if (!root || !patch) return D2D_TEST_SKIPPED;
    bool passed = true;
    for (int seed : { 4660, 12345, 24680 }) passed = play(root, patch, seed) && passed;
    return passed ? 0 : 1;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Countess test: %s\n", error.what());
    return 1;
}
