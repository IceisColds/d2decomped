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
        // A missing supply is an errand now. Start with nothing usable and
        // fill the pack with marked rings. Only the runner's gold can pay.
        const auto prepare = [&](int gold, int cancel) {
            World camp(&*data, -1, -1);
            camp.enter(create("Lead"));
            auto fresh = create("Scout");
            std::erase_if(fresh.items, [](const auto& item) { return item.location != save::item_location::kEquipped; });
            for (auto& item : fresh.items) {
                item.max_durability = 20;
                item.durability = 0;
            }
            fresh.stats.values[save::kGold] = gold;
            fresh.stats.values[save::kGoldBank] = 0;
            for (int count = 0; count < 40; ++count) {
                auto ring = d2d::test::bag_item("rin", count % 10, count / 10);
                ring.uid = 7000 + count;
                camp.by_hand.gear.insert(ring.uid);
                fresh.items.push_back(std::move(ring));
            }
            auto& scout = camp.join(std::move(fresh));
            scout.offline_follower = true;
            scout.character.stats.values[save::kLife] /= 2;
            IndependentParty test;
            if (!test.start_countess(camp, scout.id)) throw std::runtime_error("select scout");
            bool cancelled = false;
            for (int frame = 0; frame < 3000; ++frame) {
                test.prepare(camp, true, false, {});
                const auto now = std::uint32_t(10000 + frame * kTickMs);
                test.tick(camp, {}, now + kTickMs, now, false);
                const auto& trip = test.trip();
                if (trip.finished() || trip.stage != CountessTrip::Stage::prepare) break;
                if (!cancelled && cancel >= 0 && int(trip.chore) == cancel) {
                    test.request(false);
                    cancelled = true;
                }
            }
            const auto& trip = test.trip();
            if (scout.held || std::ranges::count_if(scout.character.items, [&](const auto& item) {
                    return item.code == "rin" && camp.by_hand.has(item);
                }) != 40) throw std::runtime_error("lost marked gear");
            if (cancel >= 0) {
                if (!cancelled || !trip.finished() || trip.reason != "recalled" || !camp.here(scout))
                    throw std::runtime_error("recall in camp");
            } else if (!gold) {
                if (!trip.finished() || trip.reason.find("gold") == std::string::npos)
                    throw std::runtime_error("missing gold reason: " + trip.reason);
            } else {
                camp.act_as(scout);
                const auto check = snapshot_from(camp);
                if (trip.stage != CountessTrip::Stage::tower || weapon_failing(camp) || unarmed(camp)
                    || potion_count(check, true) < 2 || !has_portal(camp) || free_cells(camp) < 4 || check.life < check.max_life)
                    throw std::runtime_error("town preparation: " + trip.reason);
            }
        };
        // A working starter axe used to keep a better weapon in the
        // pack for the entire trip, even when the starter broke en route.
        for (const bool marked : { false, true }) {
            World camp(&*data, -1, -1);
            auto home = create("Home");
            d2d::rules::quest::set(home.header.quests[0], d2d::rules::CainQuest::kQuest, 0);
            camp.enter(std::move(home));
            auto fresh = new_character(*data, save::kBarbarian, "Scout", false, true, random);
            d2d::rules::quest::set(fresh.header.quests[0], d2d::rules::CainQuest::kQuest, 0);
            fresh.header.level = 36;
            fresh.stats.values[save::kLevel] = 36;
            fresh.stats.values[save::kExp] = data->exp_next.at(35);
            fresh.header.waypoints[0][0] |= 1;
            std::erase_if(fresh.items, [](const auto& item) { return item.location != save::item_location::kEquipped; });
            const auto axe = std::ranges::find(fresh.items, save::body_location::kRightArm, &save::Item::slot);
            if (axe == fresh.items.end()) throw std::runtime_error("missing starter axe");
            axe->uid = 9101;
            auto better = *axe;
            better.uid = 9102;
            better.location = save::item_location::kStored;
            better.panel = save::item_panel::kInventory;
            better.slot = better.column = better.row = 0;
            better.quality = 4;
            better.identified = false;
            better.props.push_back({ .stat = save::kMaxDamage, .value = 20 });
            fresh.items.push_back(better);
            if (const auto error = store.save(fresh.header, fresh.stats, fresh.items); !error.empty()) throw std::runtime_error(error);
            auto loaded = store.load("Scout", *data);
            if (!loaded) throw std::runtime_error(loaded.error());
            auto& scout = camp.join(std::move(*loaded));
            scout.offline_follower = true;
            if (marked) camp.by_hand.lock(9102, true);
            IndependentParty test;
            if (!test.start_countess(camp, scout.id)) throw std::runtime_error("select barbarian");
            for (std::uint32_t now = 10000; now < 50000 && test.trip().stage == CountessTrip::Stage::prepare; now += kTickMs) {
                test.prepare(camp, true, false, {});
                test.tick(camp, {}, now + kTickMs, now, false);
                if (test.trip().chore != CountessTrip::Chore::none || test.trip().finished()) break;
            }
            const auto& items = scout.character.items;
            const auto worn = std::ranges::find_if(items, [](const auto& item) {
                return item.location == save::item_location::kEquipped && item.slot == save::body_location::kRightArm;
            });
            if (scout.held || std::ranges::count(items, 9101u, &save::Item::uid) != 1
                || std::ranges::count(items, 9102u, &save::Item::uid) != 1) throw std::runtime_error("lost trip weapon");
            if (worn == items.end() || worn->uid != (marked ? 9101u : 9102u))
                throw std::runtime_error("wrong trip weapon");
        }
        // A broken ethereal weapon cannot be repaired. Use a working spare
        // from the pack and keep both marked weapons through the swap.
        {
            World camp(&*data, -1, -1);
            camp.enter(create("Leader"));
            auto fresh = create("Spare");
            auto& pack = fresh.items;
            const auto weapon = std::ranges::find(pack, save::body_location::kRightArm, &save::Item::slot);
            if (weapon == pack.end()) throw std::runtime_error("no starter weapon");
            auto spare = *weapon;
            weapon->ethereal = true;
            weapon->uid = 8001;
            weapon->max_durability = 20;
            weapon->durability = 0;
            fresh.stats.values[save::kGold] = 1000;
            spare.identified = false;
            spare.quality = 4;
            spare.uid = 8002;
            spare.id = 8002;
            spare.slot = 0;
            spare.location = save::item_location::kStored;
            spare.panel = save::item_panel::kInventory;
            spare.column = 6;
            spare.row = 0;
            spare.max_durability = spare.durability = 20;
            pack.push_back(std::move(spare));
            camp.by_hand.gear.insert(8001);
            camp.by_hand.gear.insert(8002);
            auto& scout = camp.join(std::move(fresh));
            scout.offline_follower = true;
            IndependentParty test;
            if (!test.start_countess(camp, scout.id)) throw std::runtime_error("select spare");
            for (std::uint32_t now = 10000; now < 30000 && test.trip().stage == CountessTrip::Stage::prepare; now += kTickMs) {
                test.prepare(camp, true, false, {});
                test.tick(camp, {}, now + kTickMs, now, false);
            }
            if (test.trip().stage != CountessTrip::Stage::tower || scout.held ||
                std::ranges::count_if(scout.character.items, [&](const auto& item) {
                    return camp.by_hand.has(item) && ((item.uid == 8001 && item.location == save::item_location::kStored)
                        || (item.uid == 8002 && item.location == save::item_location::kEquipped));
                }) != 2) throw std::runtime_error("spare weapon: " + test.trip().reason);
        }
        // Without the charm bag a charm works in the pack: making room leaves it there.
        {
            World camp(&*data, -1, -1);
            camp.enter(create("Holder"));
            auto fresh = create("Charms");
            std::erase_if(fresh.items, [](const auto& item) { return item.location != save::item_location::kEquipped; });
            for (int count = 0; count < 40; ++count) fresh.items.push_back(d2d::test::bag_item(count < 20 ? "cm1" : "rin", count % 10, count / 10));
            fresh.stats.values[save::kGold] = 50000;
            auto& scout = camp.join(std::move(fresh));
            scout.offline_follower = true;
            IndependentParty test;
            if (!test.start_countess(camp, scout.id)) throw std::runtime_error("select charms");
            for (std::uint32_t now = 10000; now < 130000 && test.trip().stage == CountessTrip::Stage::prepare; now += kTickMs) {
                test.prepare(camp, true, false, {});
                test.tick(camp, {}, now + kTickMs, now, false);
            }
            if (test.trip().stage == CountessTrip::Stage::stopped || std::ranges::count_if(scout.character.items, [](const auto& item) {
                    return item.code == "cm1" && item.panel == save::item_panel::kInventory;
                }) != 20) throw std::runtime_error("charms moved: " + test.trip().reason);
        }
        prepare(50000, -1);
        prepare(0, -1);
        using Chore = CountessTrip::Chore;
        for (const auto step : { Chore::room, Chore::repair, Chore::heal, Chore::potions, Chore::scroll })
            prepare(50000, int(step));
        refuse([](Character& hero) { hero.header.waypoints[0] = {}; }, "waypoint");
    }
    // Start from Dark Wood, the closest lit waypoint. Only a runner
    // operating the Black Marsh lamp may light it (FUN_00584e30).
    if (seed == 4660) {
        const auto walk = [&](bool recall, bool die) {
            World game(&*data, -1, -1);
            game.enter(create("Home"));
            auto& scout = game.join(create("Walker"));
            scout.offline_follower = true;
            const int marsh = waypoint_index(*data, ids::kBlackMarsh);
            const int wood = waypoint_index(*data, ids::kDarkWood);
            if (marsh < 0 || wood < 0) throw std::runtime_error("missing lamps");
            auto& lamps = scout.character.header.waypoints[0];
            lamps.at(marsh / 8) &= std::uint8_t(~(1 << (marsh % 8)));
            lamps.at(wood / 8) |= std::uint8_t(1 << (wood % 8));
            IndependentParty test;
            if (!test.start_countess(game, scout.id)) throw std::runtime_error("select walker");
            bool away = false, arrived = false;
            for (int frame = 0; frame < 6000 && !test.trip().finished(); ++frame) {
                test.prepare(game, true, false, {});
                const auto now = std::uint32_t(50000 + kTickMs * frame);
                test.tick(game, {}, now + kTickMs, now, false);
                if (!game.here(scout) && !away) {
                    if (!scout.on_level || scout.on_level->id != ids::kDarkWood) throw std::runtime_error("wrong starting waypoint");
                    away = true;
                    if (recall) test.request(false);
                    if (die) {
                        game.act_as(scout);
                        game.swap_to(scout.on_level);
                        scout.character.stats.values[save::kLife] = 0;
                        game.fight.set_pmode(kModeDT, now);
                        game.act_as(game.lead());
                        game.swap_to(&data->town);
                    }
                }
                if (scout.on_level && scout.on_level->id == ids::kBlackMarsh) arrived = true;
                if (scout.character.header.waypoint(0, marsh)) {
                    if (!arrived || recall || die) throw std::runtime_error("remote waypoint");
                    if (test.trip().stage == CountessTrip::Stage::tower) return;
                }
            }
            if (!away || (!recall && !die) || !test.trip().finished() || !game.here(scout)
                || test.trip().deaths != int(die) || !scout.corpses.empty())
                throw std::runtime_error("waypoint walk: " + test.trip().reason);
        };
        walk(false, false);
        walk(true, false);
        walk(false, true);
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
