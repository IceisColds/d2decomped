// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The walk's step aside (d2d's own: game.exe has no autopilot) is for a hero something holds, not one who casts, and
// it doesn't leave the level: a Barbarian who shouted twice outside Kurast stepped back into town, 250 times over.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <walker.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    namespace ids = d2d::rules::level_ids;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kBarbarian, "Rurik", false, true, rng);
    Character character;
    character.name = "Rurik";
    character.character_class = d2d::d2s::kBarbarian;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = true;
    character.expansion = true;
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    auto& rurik = world.lead();

    // On foot out of the camp, to the spot he comes out at.
    std::uint32_t now = 1000;
    d2d::autopilot::Walker way_out;
    for (int tick = 0; tick < 3000 && world.level->id != ids::kBloodMoor; ++tick, now += kTickMs) {
        std::vector<Command> commands;
        static_cast<void>(way_out.over(world, commands, ids::kBloodMoor));
        std::vector<Order> orders;
        for (auto& command : commands) orders.push_back({ rurik.id, std::move(command) });
        world.tick(orders, now + kTickMs, now);
    }
    assert(world.level->id == ids::kBloodMoor);
    world.fight.monsters.clear();
    rurik.pmode = -1;

    // Where he's sent over `ticks` on that spot, after `cast` ticks of casting.
    const auto sent = [&](int cast, int ticks) {
        std::vector<std::pair<float, float>> spots;
        d2d::autopilot::Walker walker;
        for (int tick = 0; tick < cast + ticks; ++tick) {
            rurik.pmode = tick < cast ? 1 : -1;
            std::vector<Command> commands;
            static_cast<void>(walker.over(world, commands, ids::kColdPlains));
            for (const auto& command : commands)
                if (const auto* move = std::get_if<cmd::Move>(&command)) spots.emplace_back(move->x, move->y);
        }
        return spots;
    };
    const auto free = sent(0, 10), shouted = sent(30, 10), held = sent(0, 58);
    assert(!free.empty() && !shouted.empty());
    std::printf("from %.2f %.2f to %.2f %.2f, after two shouts to %.2f %.2f\n", double(rurik.player.x), double(rurik.player.y), double(free[0].first),
                double(free[0].second), double(shouted[0].first), double(shouted[0].second));
    assert(shouted[0] == free[0]);
    std::puts("OK: a cast is no hindrance");

    int asides = 0;
    for (const auto& [spot_x, spot_y] : held) {
        assert(spot_x >= 0 && spot_y >= 0 && spot_x < float(world.level->ds1.width()) && spot_y < float(world.level->ds1.height()));
        asides += std::pair{ spot_x, spot_y } != free[0];
    }
    std::printf("held there: %d steps aside\n", asides);
    assert(asides > 0);
    std::puts("OK: a step aside stays on the level");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_step_aside: %s\n", error.what());
    return 1;
}
