// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include "stash_fixture.hpp"

#include <autopilot.hpp>
#include <character_store.hpp>
#include <countess_trip.hpp>
#include <d2s.hpp>
#include <d2s_items.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <independent_party.hpp>
#include <level.hpp>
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
    d2d::test::StashFolder folder("test_countess_session");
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
    IndependentParty party;
    if (party.start_countess(world, leader.id) || !party.start_countess(world, runner.id)
        || party.start_countess(world, escort.id)) throw std::runtime_error("selection");
    party.prepare(world, true, false, {});
    if (seed == 4660) {
        // A refusal is an idle turn in camp, with the missing requirement named.
        const auto refuse = [&](const auto& remove, const char* expected) {
            auto original = runner.character;
            remove(runner.character);
            CountessTrip blocked;
            blocked.runner = runner.id;
            Brain probe;
            probe.set_enabled(true);
            std::vector<Order> orders;
            blocked.tick(world, probe, false, orders);
            if (!blocked.finished() || !orders.empty() || blocked.reason.find(expected) == std::string::npos)
                throw std::runtime_error(expected);
            runner.character = std::move(original);
        };
        refuse([](Character& hero) { hero.stats.values[save::kLevel] = 1; }, "level");
        refuse([](Character& hero) {
            for (auto& item : hero.items)
                if (item.location == save::item_location::kEquipped) { item.max_durability = 10; item.durability = 0; }
        }, "weapon");
        refuse([](Character& hero) {
            std::erase_if(hero.items, [](const auto& item) { return is_healing(item.code) || is_rejuv(item.code); });
        }, "potion");
        refuse([](Character& hero) {
            std::erase_if(hero.items, [](const auto& item) { return item.code == "tsc" || item.code == "tbk"; });
        }, "portal");
        refuse([](Character& hero) {
            for (int count = 0; count < 40; ++count) hero.items.push_back(d2d::test::bag_item("hp1", count % 10, count / 10));
        }, "space");
        refuse([](Character& hero) { hero.header.waypoints[0] = {}; }, "waypoint");
    }
    const auto origin = leader.player.x;
    const auto start = std::chrono::steady_clock::now();
    bool apart = false, followed = false;
    for (int frame = 0; frame < 16000; ++frame) {
        party.prepare(world, true, false, {});
        if (!party.active() || world.runner_id != runner.id) throw std::runtime_error("runner not seated");
        const auto now = std::uint32_t(50000 + kTickMs * frame);
        std::vector<Order> manual;
        if (frame % 150 == 0) manual.push_back({ leader.id, cmd::Move{ float(origin) + (frame % 300 ? 4.f : -4.f), float(leader.player.y), true } });
        const auto before = escort.player.x;
        party.tick(world, manual, now + kTickMs, now, false);
        if (!world.here(runner)) {
            apart = true;
            followed |= before != escort.player.x;
        }
        if (world.actor != &leader || world.level != &data->town || leader.autopiloted || !world.here(escort))
            throw std::runtime_error("leader or escort displaced");
        const auto& trip = party.trip();
        if (!trip.finished()) continue;
        const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        std::printf("SESSION,%d,%d,%.3f,%d,%d,%d,%d,%s\n", seed, trip.ticks, wall, trip.deaths,
                    int(trip.killed), trip.stashed, int(followed), trip.reason.c_str());
        if (!apart || !followed || !world.here(runner) || !trip.killed || !trip.stashed || party.requested()) return false;
        party.prepare(world, true, false, {});
        return !party.active() && !world.split_levels && world.runner_id == -1;
    }
    return false;
}
}  // namespace

int main() try {
    d2d::game::Level field;
    field.ds1 = d2d::ds1::Map(32, 32, 1, 1);
    field.walk.resize(160 * 160);
    bool spent = false;
    const auto search = [&] {
        PathFinder travel, attack;
        PathFinder::OnePlan limit(travel, attack, &spent);
        return travel.to_spot(field, 4.f, 5.f, 24.f, 25.f, 1.f).reached;
    };
    if (!search() || search()) throw std::runtime_error("second route in another area");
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
