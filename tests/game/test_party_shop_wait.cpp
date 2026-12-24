// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The leader's shop window waits for a follower still on its way with
// something to buy (trade, follower_buying: d2d's own), and shuts all the
// same on one who never comes.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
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
        character.stats.values[d2d::d2s::kGold] = 3000;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        std::erase_if(character.items, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_healing(item.code); });
        return character;
    };
    const auto healing = [](const World::Player& hero) {
        return int(std::ranges::count_if(hero.character.items, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_healing(item.code); }));
    };
    for (const bool comes : { true, false }) {
        set_map_seed(*data, seed, 0);
        World trip(&*data, -1, -1);
        trip.enter(make(1, "Runner"));
        trip.join(make(3, "Guard")).offline_follower = true;
        auto& guard = *trip.players.back();
        auto& lead = trip.lead();
        d2d::autopilot::Brain runner, helper;
        runner.set_enabled(true);
        std::uint32_t now = 60 * kTickMs;
        int open_ticks = 0;
        bool shut = false;
        for (int tick = 0; tick < 3000 && !shut; ++tick, now += kTickMs) {
            trip.act_as(lead);
            auto decision = runner.tick(d2d::autopilot::snapshot_from(trip));
            std::vector<Order> orders;
            for (auto& command : decision.commands) orders.push_back({ lead.id, std::move(command) });
            if (comes || open_ticks == 0) helper.assist(trip, guard, orders);
            trip.tick(orders, now + kTickMs, now);
            if (lead.store.npc >= 0) {
                if (open_ticks++ == 0) {                               // caught well behind as it opens
                    const auto [far_x, far_y] = trip.level->nearest_free(lead.player.x - 11, lead.player.y);
                    guard.player.x = far_x;
                    guard.player.y = far_y;
                    guard.player.walking = false;
                    guard.player.path.clear();
                }
            } else {
                shut = open_ticks > 0;
            }
        }
        std::printf("comes %d: open %d ticks, follower %d healing\n", int(comes), open_ticks, healing(guard));
        assert(shut);
        assert(comes ? healing(guard) >= 4 : open_ticks < 250);
    }
    std::puts("OK: the shop waits for a follower on its way, not for good");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_shop_wait: %s\n", error.what());
    return 1;
}
