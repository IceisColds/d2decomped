// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <character.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <independent_party.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <quests_act5.hpp>
#include <world.hpp>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <stdexcept>
#include <utility>
#include <vector>

// A finished trip must not interrupt field combat. Let the leader play on
// until a normal town visit, with a deadline if that visit never comes.
int main() try {
    using namespace d2d::game;
    namespace ids = d2d::rules::level_ids;
    const auto* root = std::getenv("D2_MPQ_DIR");
    if (!root || !std::filesystem::exists(std::filesystem::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const auto* patch = std::getenv("D2_PATCH_INSTALLER");
    auto data = load_game_data(root, patch ? std::filesystem::path(patch) : std::filesystem::path{}, 4660);
    if (!data) throw std::runtime_error("data");
    d2d::rules::Rng random(7);
    const auto create = [&](const char* name) {
        auto fresh = new_character(*data, 1, name, false, true, random);
        Character hero;
        hero.name = name;
        hero.expansion = true;
        hero.character_class = 1;
        hero.header = std::move(fresh.header);
        hero.stats = std::move(fresh.stats);
        hero.items = std::move(fresh.items);
        hero.panel = panel_stats(*data, hero.header, hero.items, hero.stats);
        return hero;
    };
    // A leader done with Normal would be off to Nightmare, which calls the runner back. It fights on till the runner's home.
    {
        World camp(&*data, -1, -1);
        auto veteran = create("Veteran");
        veteran.stats.values[d2d::d2s::kLevel] = 38;
        veteran.stats.values[d2d::d2s::kGoldBank] = 200000;
        veteran.header.difficulty = { 0x80, 0x00, 0x00 };
        d2d::rules::quest::set(veteran.header.quests[0], d2d::rules::EveQuest::kQuest, 0);
        for (std::size_t index = 0; index < 39; ++index) veteran.header.waypoints[0].at(index >> 3) |= std::uint8_t(1 << (index & 7));
        auto traveller = create("Traveller");
        traveller.header.waypoints = veteran.header.waypoints;
        traveller.stats.values[d2d::d2s::kLevel] = 30;
        camp.enter(std::move(veteran));
        auto& away = camp.join(std::move(traveller));
        away.offline_follower = true;
        d2d::autopilot::IndependentParty trip;
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        if (!trip.start_countess(camp, away.id)) throw std::runtime_error("traveller not sent");
        for (std::uint32_t frame = 0; frame < 3000 && in_town(camp.level); ++frame) {
            const auto now = 1000 + frame * kTickMs;
            trip.prepare(camp, true, false, {});
            trip.tick(camp, {}, now + kTickMs, now, true, &brain);
            if (!trip.requested()) throw std::runtime_error("the leader called the runner back: " + trip.trip().reason);
        }
        std::printf("with a runner away: %s\n", brain.status().objective.c_str());
        if (in_town(camp.level) || brain.status().objective != "The Throne of Destruction") throw std::runtime_error("the leader's own errand");
    }
    World world(&*data, -1, -1);
    world.enter(create("One"));
    auto& runner = world.join(create("Two"));
    auto& escort = world.join(create("Three"));
    runner.offline_follower = escort.offline_follower = true;
    for (const auto* name : { "Four", "Five", "Six", "Seven", "Eight" })
        world.join(create(name)).offline_follower = true;
    // Meet the solo route minimum without changing life or equipment.
    runner.character.header.level = 10;
    runner.character.stats.values[d2d::d2s::kLevel] = 10;
    runner.character.stats.values[d2d::d2s::kExp] = data->exp_next.at(9);
    const int lamp = waypoint_index(*data, ids::kBlackMarsh);
    if (lamp < 0) throw std::runtime_error("no waypoint");
    runner.character.header.waypoints[0][0] |= 1;
    runner.character.header.waypoints[0].at(lamp / 8) |= std::uint8_t(1 << (lamp % 8));
    auto& leader = world.lead();
    const auto* town = world.level;
    d2d::autopilot::IndependentParty party;
    if (!party.start_countess(world, runner.id)) throw std::runtime_error("not sent");
    party.prepare(world, true, false, {});
    using d2d::autopilot::ClientAction;
    d2d::autopilot::Brain pilot;
    pilot.set_enabled(true);
    std::uint32_t clock_ms = 1000;
    const auto initial = leader.character.stats.get(d2d::d2s::kExp);
    double total = 0, slowest = 0;
    int samples = 0;
    for (std::uint32_t frame = 0; frame < 1200 && party.requested(); ++frame) {
        const auto now = clock_ms;
        clock_ms += kTickMs;
        const auto start = std::chrono::steady_clock::now();
        party.prepare(world, true, false, {});
        party.tick(world, {}, now + kTickMs, now, true, &pilot);
        const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        total += elapsed;
        if (elapsed > slowest) slowest = elapsed;
        ++samples;
        if (!in_town(world.level) && !world.here(runner) && leader.character.stats.get(d2d::d2s::kExp) > initial) break;
    }
    std::printf("eight heroes %d ticks mean %.3f ms max %.3f ms exp %lld trip %s\n",
                samples, total / samples, slowest, static_cast<long long>(leader.character.stats.get(d2d::d2s::kExp)), party.trip().reason.c_str());
    if (!party.requested() || runner.on_level == town || in_town(world.level) || !world.here(escort) || world.here(runner) || leader.character.stats.get(d2d::d2s::kExp) <= initial)
        throw std::runtime_error("no field experience during trip");
    auto danger = d2d::autopilot::snapshot_from(world);
    danger.life = 1;
    d2d::autopilot::Brain emergency;
    emergency.set_enabled(true);
    const auto retreat = emergency.tick(danger);
    if (retreat.action != ClientAction::none || retreat.status.chickens || retreat.status.phase != d2d::autopilot::Phase::travel)
        throw std::runtime_error("critical life failed to trigger local retreat");
    party.request(false);
    for (auto now = clock_ms; now < clock_ms + 1500 * kTickMs; now += kTickMs) {
        party.prepare(world, true, false, {});
        if (!party.active()) {
            if (now < clock_ms + 100 * kTickMs) throw std::runtime_error("forced home immediately");
            if (world.level != town || world.split_levels || world.runner_id != -1) throw std::runtime_error("regrouped wrongly");
            std::printf("regroup after %u ticks\n", (now - clock_ms) / kTickMs);
            if (!party.start_countess(world, runner.id)) throw std::runtime_error("second launch");
            party.prepare(world, true, false, {});
            const auto* field = data->level(ids::kBloodMoor);
            if (!field) throw std::runtime_error("no field");
            world.act_as(runner);
            world.go_alone(field, field->start.first, field->start.second, "test");
            world.act_as(leader);
            if (!party.defer(ClientAction::next_difficulty) || party.requested())
                throw std::runtime_error("restart did not recall runner");
            party.prepare(world, true, false, {});
            if (!party.active() || party.take_restart() != ClientAction::none)
                throw std::runtime_error("restart before regroup");
            world.act_as(runner);
            world.go_alone(town, town->start.first, town->start.second, "test");
            world.act_as(leader);
            party.prepare(world, true, false, {});
            if (party.active() || party.take_restart() != ClientAction::next_difficulty || party.take_restart() != ClientAction::none)
                throw std::runtime_error("lost or repeated restart");
            return 0;
        }
        party.tick(world, {}, now + kTickMs, now, true, &pilot);
    }
    throw std::runtime_error("the leader never came home");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
