// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Once the waves are over, a dry follower gets one shopping trip before
// the Chamber. A stocked party takes the portal straight away.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <quests_act5.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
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
    const auto fill = [](World::Player& hero, int healing, int mana) {
        auto& items = hero.character.items;
        const auto model = std::ranges::find_if(items, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_healing(item.code); });
        assert(model != items.end());
        d2d::d2s::Item potion = *model;
        std::erase_if(items, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_potion(item.code); });
        potion.location = d2d::d2s::item_location::kStored;
        potion.panel = d2d::d2s::item_panel::kInventory;
        for (int count = 0; count < healing + mana; ++count) {
            potion.code = count < healing ? "hp3" : "mp3";
            potion.id = 900000 + int(hero.id) * 100 + count;
            potion.column = count % 10;
            potion.row = count / 10;
            items.push_back(potion);
        }
    };
    const auto carried = [](const World::Player& hero) {
        return int(std::ranges::count_if(hero.character.items, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_potion(item.code); }));
    };
    for (const bool dry : { true, false }) {
        set_map_seed(*data, seed, 0);
        World world(&*data, -1, -1);
        world.enter(make(4, "Leader"));
        auto& guard = world.join(make(3, "Guard"));
        guard.offline_follower = true;
        auto& leader = world.lead();
        for (const auto& player : world.players) {
            auto& stats = player->character.stats.values;
            stats[d2d::d2s::kLevel] = 40;       // a new one goes and levels up first
            stats[d2d::d2s::kMaxLife] = stats[d2d::d2s::kLife] = 500 << 8;
            stats[d2d::d2s::kGold] = 20000;
            auto& bits = player->character.header.quests[0];
            for (const int quest : { d2d::rules::SiegeQuest::kQuest, d2d::rules::RescueQuest::kQuest, d2d::rules::PrisonQuest::kQuest, d2d::rules::BetrayalQuest::kQuest, d2d::rules::RiteQuest::kQuest }) {
                d2d::rules::quest::set(bits, quest, 0);
                d2d::rules::quest::set(bits, quest, 13);
            }
            for (std::size_t index = 0; index < 39; ++index) player->character.header.waypoints[0][index >> 3] |= std::uint8_t(1 << (index & 7));
        }
        world.act5_join();
        fill(leader, 6, 14);
        fill(guard, dry ? 0 : 6, dry ? 0 : 14);
        const Level* throne = data->level(d2d::rules::level_ids::kThroneOfDestruction);
        assert(throne && !throne->warps.empty());
        const auto [spot_x, spot_y] = throne->nearest_free(throne->warps.front().unit_x, throne->warps.front().unit_y);
        world.arrive(throne, spot_x, spot_y, "the Throne");
        world.eve.baal_gone_in();
        place(guard, leader.player.x, leader.player.y);

        d2d::autopilot::Brain brain, helper;
        brain.set_enabled(true);
        std::uint32_t now = 60 * kTickMs;
        int trips = 0;
        bool chamber = false;
        for (int tick = 0; tick < 3000 && !chamber; ++tick, now += kTickMs) {
            const bool town = in_town(world.level);
            if (!town) world.fight.monsters.clear();
            auto decision = brain.tick(d2d::autopilot::snapshot_from(world));
            std::vector<Order> orders;
            for (auto& command : decision.commands) orders.push_back({ leader.id, std::move(command) });
            helper.assist(world, guard, orders);
            world.tick(orders, now + kTickMs, now);
            if (!town && in_town(world.level)) ++trips;
            chamber = world.level->id == d2d::rules::level_ids::kWorldstoneChamber;
        }
        std::printf("a follower %s: trips %d, at the chamber %d, with %d potions\n", dry ? "with none" : "with enough", trips, int(chamber), carried(guard));
        std::fflush(stdout);
        assert(chamber);
        assert(trips == int(dry));
        assert(carried(guard) >= 7);
    }
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_baal_stock_up: %s\n", error.what());
    return 1;
}
