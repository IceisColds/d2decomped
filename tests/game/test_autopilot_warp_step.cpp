// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The autopilot's walks don't click a warp they aren't taking (Walker::follow).
// Down the City of the Damned's stairs (seed 4660, Normal) the player stands
// in the River of Flame on its warp back up, in the warp's click box (World::
// warp_clicked). A walk from there to any room of the River must not send a
// fresh Move into that box: World::apply takes a clicked warp in reach at
// once, and the party went back up and down every tick.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <walker.hpp>
#include <world.hpp>

#include <algorithm>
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
namespace areas = d2d::rules::level_ids;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) { std::printf("SKIP: no d2data.mpq\n"); return D2D_TEST_SKIPPED; }
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, 1, "Lyra", false, true, rng);
    Character character;
    character.name = "Lyra";
    character.character_class = 1;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = true;
    character.expansion = true;
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(character);
    const auto* city = data->level(areas::kCityOfTheDamned);
    assert(city && city->ds1.width() > 0);
    world.arrive(city, city->start.first, city->start.second, "the test's start");
    const auto down = std::ranges::find(world.level->warps, areas::kRiverOfFlame, &LevelWarp::destination);
    assert(down != world.level->warps.end());
    world.travel_warp(*down);
    assert(world.level->id == areas::kRiverOfFlame);
    const float start_x = world.lead().player.x, start_y = world.lead().player.y;
    const bool on_box = std::ranges::any_of(world.level->warps, [&](const LevelWarp& warp) { return World::warp_clicked(warp, start_x, start_y); });
    std::printf("arrived at %.1f %.1f, %s a warp's click box\n", double(start_x), double(start_y), on_box ? "in" : "outside");

    // Walks to the River's rooms, as explore() sends them, from the arrival spot.
    int walks = 0;
    for (const auto& room : world.level->rooms) {
        auto& lead = world.lead();
        lead.player.x = start_x;
        lead.player.y = start_y;
        lead.player.walking = true;                    // the arrival's ExitWalk under way
        lead.player.path.clear();
        const float room_x = float(room.x) + float(room.width) / 2, room_y = float(room.y) + float(room.height) / 2;
        d2d::autopilot::Walker walker;
        for (int tick = 0; tick < 3; ++tick) {
            std::vector<Command> commands;
            static_cast<void>(walker.to(world, commands, room_x, room_y, 2.f));
            for (const auto& command : commands) {
                const auto* move = std::get_if<cmd::Move>(&command);
                if (!move || !move->fresh) continue;
                for (const auto& warp : world.level->warps)
                    if (World::warp_clicked(warp, move->x, move->y)) {
                        std::printf("a walk toward %.1f %.1f clicks the warp to %d at %.2f %.2f\n", double(room_x), double(room_y), warp.destination, double(move->x), double(move->y));
                        return 1;
                    }
            }
            lead.player.walking = false;               // the next tick's Move is sent at once
        }
        ++walks;
    }
    std::printf("%d walks, none clicked a warp\n", walks);
    assert(walks > 0);

    // And the walk gets away: two seconds on, the player is off the warp and still in the River.
    {
        auto& lead = world.lead();
        lead.player.x = start_x;
        lead.player.y = start_y;
        lead.player.walking = false;
        lead.player.path.clear();
        const auto& room = world.level->rooms.front();
        const float room_x = float(room.x) + float(room.width) / 2, room_y = float(room.y) + float(room.height) / 2;
        d2d::autopilot::Walker walker;
        std::uint32_t now = 60 * kTickMs;
        for (int tick = 0; tick < 50; ++tick, now += kTickMs) {
            std::vector<Command> commands;
            static_cast<void>(walker.to(world, commands, room_x, room_y, 2.f));
            std::vector<Order> orders;
            for (auto& command : commands) orders.push_back({ lead.id, std::move(command) });
            world.tick(orders, now + kTickMs, now);
            assert(world.level->id == areas::kRiverOfFlame);
        }
        const float moved = std::hypot(lead.player.x - start_x, lead.player.y - start_y);
        std::printf("two seconds on: %.1f cells from the arrival\n", double(moved));
        assert(moved > 2.f);
    }
    std::printf("autopilot_warp_step: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "autopilot_warp_step: %s\n", error.what());
    return 1;
}
