// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// An offline party hero refills its potions from the leader's open shop with
// its own gold (Brain::assist, potion_purchase: d2d's own, game.exe has no
// offline party). A follower with no potions and a full purse leaves town
// with healing potions bought, and less gold. One with no gold buys half of
// them with the leader's (share_supplies).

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
    const auto healing = [](const World::Player& hero) {
        return std::ranges::count_if(hero.character.items, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_healing(item.code); });
    };
    for (const int purse : { 2000, 0 }) {
        set_map_seed(*data, seed, 0);
        World trip(&*data, -1, -1);
        trip.enter(make(1, "Runner"));
        trip.join(make(3, "Guard")).offline_follower = true;
        trip.lead().character.stats.values[d2d::d2s::kGold] = 2000;
        auto& guard = *trip.players.back();
        std::erase_if(guard.character.items, [](const d2d::d2s::Item& item) {
            return d2d::autopilot::is_healing(item.code) || d2d::autopilot::is_mana(item.code);
        });
        guard.character.stats.values[d2d::d2s::kGold] = purse;
        d2d::autopilot::Brain runner, helper;
        runner.set_enabled(true);
        std::uint32_t now = 60 * kTickMs;
        for (int tick = 0; tick < 2000 && in_town(trip.level); ++tick) {
            auto decision = runner.tick(d2d::autopilot::snapshot_from(trip));
            std::vector<Order> orders;
            for (auto& command : decision.commands) orders.push_back({ trip.lead().id, std::move(command) });
            helper.assist(trip, guard, orders);
            trip.tick(orders, now + kTickMs, now);
            now += kTickMs;
        }
        assert(!in_town(trip.level));
        const auto bought = healing(guard);
        std::printf("purse %d: %d healing potions, %lld gold left\n", purse, int(bought),
            static_cast<long long>(guard.character.stats.get(d2d::d2s::kGold)));
        if (purse > 0) {
            assert(bought >= 3);
            assert(guard.character.stats.get(d2d::d2s::kGold) < purse);
        } else {
            assert(bought * 2 >= d2d::autopilot::potions_wanted(trip, true));       // half of what it carries, on the leader
        }
    }
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_potions: %s\n", error.what());
    return 1;
}
