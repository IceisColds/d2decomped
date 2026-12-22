// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A follower of the offline party short of potions goes to town alone (d2d's own:
// supply_run, World::step_out): out through a portal, no part of the ticks for
// fifteen seconds, back beside the leader wherever that is, with potions its own
// gold paid for. One at a time; not with a monster near, nor with no gold; back
// at once when the party comes to town.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <ds1.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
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

using namespace d2d::game;

namespace fs = std::filesystem;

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
    const auto potions = [](const World::Player& hero) {
        return int(std::ranges::count_if(hero.character.items, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_potion(item.code); }));
    };
    const auto purse = [](const World::Player& hero) { return hero.character.stats.get(d2d::d2s::kGold); };
    enum class Case { travel, poor, monster, town };
    for (const Case what : { Case::travel, Case::poor, Case::monster, Case::town }) {
        set_map_seed(*data, seed, 0);
        World world(&*data, -1, -1);
        world.enter(make(4, "Leader"));
        world.join(make(3, "Guard")).offline_follower = true;
        world.join(make(2, "Helper")).offline_follower = true;
        auto& leader = world.lead();
        for (const auto& player : world.players) {
            std::erase_if(player->character.items, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_potion(item.code); });
            player->character.stats.values[d2d::d2s::kGold] = what == Case::poor ? 0 : 5000;
        }
        const Level* moor = data->level(d2d::rules::level_ids::kBloodMoor);
        assert(moor);
        const auto [spot_x, spot_y] = moor->nearest_free(float(moor->ds1.width()) / 2, float(moor->ds1.height()) / 2);
        world.arrive(moor, spot_x, spot_y, "the moor");

        std::array<d2d::autopilot::Brain, 2> brains;
        std::uint32_t now = 60 * kTickMs;
        const auto step = [&] {
            std::vector<Order> orders;
            for (std::size_t slot = 1; slot < world.players.size(); ++slot) brains[slot - 1].assist(world, *world.players[slot], orders);
            // A monster by the party, or none about.
            auto& monsters = world.fight.monsters;
            if (what != Case::monster) monsters.clear();
            else for (auto& monster : monsters) {
                monster.unit.x = leader.player.x + 4.f;
                monster.unit.y = leader.player.y;
                monster.hit_points = monster.stats.hit_points = 10000;
            }
            world.tick(orders, now + kTickMs, now);
            for (const auto& player : world.players) player->character.stats.values[d2d::d2s::kLife] = player->character.stats.values[d2d::d2s::kMaxLife];
            now += kTickMs;
        };
        const auto gone = [&] { return std::ranges::count_if(world.players, [](const auto& player) { return player->away_until != 0; }); };
        int tick = 0;
        for (; tick < 100 && gone() == 0; ++tick) step();
        if (what == Case::poor || what == Case::monster) {
            std::printf("case %d: %d away, %zu monsters\n", int(what), int(gone()), world.fight.monsters.size());
            assert(gone() == 0);
            assert(what != Case::monster || !world.fight.monsters.empty());
            continue;
        }
        assert(gone() == 1);
        auto& away = **std::ranges::find_if(world.players, [](const auto& player) { return player->away_until != 0; });
        assert(potions(away) >= 4 && purse(away) < 5000 && !world.here(away));
        const float left_x = away.player.x, left_y = away.player.y;
        // The party goes on without it: to the next level, or home.
        for (int wait = 0; wait < 50; ++wait) { step(); assert(gone() == 1 && world.players.size() == 3); }
        assert(away.player.x == left_x && away.player.y == left_y);
        world.act_as(leader);
        const Level* next = what == Case::town ? &data->town : data->level(d2d::rules::level_ids::kDenOfEvil);
        assert(next);
        const auto [next_x, next_y] = next->nearest_free(float(next->ds1.width()) / 2, float(next->ds1.height()) / 2);
        world.arrive(next, next_x, next_y, "a warp");
        int waited = 0;
        for (; waited < 400 && away.away_until != 0; ++waited) step();
        std::printf("case %d: back after %d more ticks, %d potions, %d gold, %.1f cells off\n", int(what), waited, potions(away), int(purse(away)),
                    double(std::hypot(away.player.x - leader.player.x, away.player.y - leader.player.y)));
        assert(away.away_until == 0 && world.here(away) && world.players.size() == 3);
        assert(what == Case::town ? waited <= 2 : waited > 250);
        assert(std::hypot(away.player.x - leader.player.x, away.player.y - leader.player.y) < 4.f);
        assert(world.fight.heroes.size() == 3 && world.elsewhere.empty());
    }
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_supply_run: %s\n", error.what());
    return 1;
}
