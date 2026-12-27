// SPDX-License-Identifier: GPL-3.0-or-later
// Reads only the staged save in the process working directory.
#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <world.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;
namespace levels = d2d::rules::level_ids;

int main(int argc, char** argv) try {
    if (argc != 3) return 2;
    const int minutes = std::stoi(argv[1]), input_seed = std::stoi(argv[2]);
    if (minutes < 1 || minutes > 6000 || input_seed < 1 || input_seed > 1000000) return 2;
    const auto seed = static_cast<std::uint32_t>(input_seed);
    const auto* mpq = std::getenv("D2_MPQ_DIR");
    const auto* patch = std::getenv("D2_PATCH_INSTALLER");
    if (!mpq || !fs::exists(fs::path(mpq) / "d2data.mpq")) return 77;
    auto data = load_game_data(mpq, patch ? fs::path(patch) : fs::path{}, seed);
    if (!data || !data->item_tables) return 2;
    data->rules.ladder_runewords = true;                          // the client's default
    // The maps stay, the rest is new each game as in ClientSession::enter, but the same in both batches.
    std::uint32_t games = 0;
    data->game_seed = seed + ++games;
    const CharacterStore store{ .dir = ".", .tables = &*data->item_tables };
    auto hero = store.load("start", *data);
    if (!hero) { std::cerr << hero.error() << '\n'; return 2; }
    set_map_seed(*data, seed, hero->header.active_difficulty());
    World world(&*data, -1, -1);
    world.enter(*hero);
    d2d::autopilot::Brain brain;
    brain.set_enabled(true);
    const auto xp = [&] { return world.lead().character.stats.get(d2d::d2s::kExp); };
    const auto progress = [&] {
        return 5 * int(world.lead().character.header.active_difficulty()) + levels::act_of(world.level->id) + 1;
    };
    const auto start_xp = xp();
    int furthest = progress(), deaths = 0, trips = 0;
    const int ticks = minutes * 60 * 25;
    std::uint32_t now = 60 * kTickMs;
    for (int tick = 0; tick < ticks; ++tick, now += kTickMs) {
        const bool town = levels::is_town(world.level->id);
        const bool dead = world.fight.dead();
        const auto decision = brain.tick(d2d::autopilot::snapshot_from(world));
        using Action = d2d::autopilot::ClientAction;
        if (decision.action != Action::none) {
            const int difficulty = world.lead().character.header.active_difficulty()
                + (decision.action == Action::next_difficulty ? 1 : decision.action == Action::previous_difficulty ? -1 : 0);
            const auto again = d2d::autopilot::rejoining(world, difficulty);
            set_map_seed(*data, seed, difficulty);
            data->game_seed = seed + ++games;
            world.enter(again);
            brain.new_game();
        } else {
            std::vector<Order> orders;
            for (const auto& c : decision.commands) orders.push_back({world.lead().id, c});
            world.tick(orders, now + kTickMs, now);
            if (!dead && world.fight.dead()) ++deaths;
            if (!town && levels::is_town(world.level->id)) ++trips;
        }
        furthest = std::max(furthest, progress());
    }
    std::ofstream out("metrics.txt");
    out << start_xp << ' ' << xp() << ' ' << deaths << ' ' << trips << ' ' << furthest << '\n';
    out.close();
    return out ? 0 : 2;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 2;
}
