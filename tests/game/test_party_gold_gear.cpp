// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// An offline party hero earns and spends its own gold (d2d's own: game.exe has
// no offline party). With a full purse it buys gear from the shop the leader
// has open and puts it on (party_gear_want, Brain::assist). Gold dropped by a
// poorer hero is left by the leader (left_to_follower) and walked onto by the
// hero.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <set>
#include <utility>
#include <vector>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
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
    World trip(&*data, -1, -1);
    trip.enter(make(1, "Runner"));
    trip.join(make(3, "Guard")).offline_follower = true;
    auto& guard = *trip.players.back();
    trip.lead().character.stats.values[d2d::d2s::kGold] = 2000;
    guard.character.stats.values[d2d::d2s::kGold] = 5000;
    std::set<int> worn_before;
    for (const auto& item : guard.character.items)
        if (item.location == d2d::d2s::item_location::kEquipped) worn_before.insert(item.id);
    d2d::autopilot::Brain runner, helper;
    runner.set_enabled(true);
    std::uint32_t now = 60 * kTickMs;
    const auto step = [&] {
        auto decision = runner.tick(d2d::autopilot::snapshot_from(trip));
        std::vector<Order> orders;
        for (auto& command : decision.commands) orders.push_back({ trip.lead().id, std::move(command) });
        helper.assist(trip, guard, orders);
        trip.tick(orders, now + kTickMs, now);
        now += kTickMs;
    };
    // Offered an upgrade: not with an empty purse, whatever the leader has, nor with the same piece still in the bags.
    // Nightmare's heroes bought one belt five times over.
    bool weighed = false;
    const auto weigh = [&] {
        auto& lead = trip.lead();
        if (weighed || lead.store.npc < 0 || lead.store.gamble) return;
        trip.act_as(guard);
        const auto want = [&] { return d2d::autopilot::party_gear_want(d2d::autopilot::snapshot_from(trip)); };
        if (const int piece = want(); piece >= 0) {
            weighed = true;
            auto& purse = guard.character.stats.values;
            const auto gold = std::exchange(purse[d2d::d2s::kGold], 0), bank = std::exchange(purse[d2d::d2s::kGoldBank], 0);
            assert(want() < 0);
            purse[d2d::d2s::kGold] = gold;
            purse[d2d::d2s::kGoldBank] = bank;
            const auto kept = guard.character.items;
            for (const auto& tab : lead.store.tabs)
                for (const auto& good : tab)
                    if (good.id == piece) {
                        const auto [column, row] = d2d::autopilot::room_in(trip, d2d::d2s::item_panel::kInventory, good);
                        auto& bag = guard.character.items.emplace_back(good);
                        bag.id = 900001;
                        bag.location = d2d::d2s::item_location::kStored;
                        bag.panel = d2d::d2s::item_panel::kInventory;
                        bag.column = column;
                        bag.row = row;
                    }
            assert(want() < 0);
            guard.character.items = kept;
        }
        trip.act_as(lead);
    };
    for (int tick = 0; tick < 2000 && in_town(trip.level); ++tick) { step(); weigh(); }
    assert(weighed);
    assert(!in_town(trip.level));
    for (int tick = 0; tick < 50; ++tick) step();      // time to put the bought piece on
    const auto bought = std::ranges::count_if(guard.character.items, [&](const d2d::d2s::Item& item) {
        return item.location == d2d::d2s::item_location::kEquipped && !worn_before.contains(item.id);
    });
    std::printf("gear: %d new pieces worn, %lld gold left\n", int(bought), static_cast<long long>(guard.character.stats.get(d2d::d2s::kGold)));
    assert(bought >= 1);
    assert(guard.character.stats.get(d2d::d2s::kGold) < 5000);

    // Gold beside the poorer hero, two steps from a rich leader.
    trip.lead().character.stats.values[d2d::d2s::kGold] = 10000;
    guard.character.stats.values[d2d::d2s::kGold] = 0;
    trip.loot.enter(trip.level);
    const auto [gold_x, gold_y] = trip.level->nearest_free(guard.player.x + 1.f, guard.player.y);
    trip.loot.put({ .code = "gld", .gold = 500 }, gold_x, gold_y, 1, trip.fight.spawning.game, now);
    for (int tick = 0; tick < 100 && guard.character.stats.get(d2d::d2s::kGold) == 0; ++tick) step();
    std::printf("gold: the hero has %lld\n", static_cast<long long>(guard.character.stats.get(d2d::d2s::kGold)));
    assert(guard.character.stats.get(d2d::d2s::kGold) >= 500);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_gold_gear: %s\n", error.what());
    return 1;
}
