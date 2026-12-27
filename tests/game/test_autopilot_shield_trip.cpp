// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Alex's: a hero in Hell with Ancients' Pledge's runes and no shield for them goes back to Normal's Lut Gholein and looks
// over Fara's plain ones, a new game each time, till one has three sockets, and comes back with the runeword on. The maps
// stay as they were. No trip without the runes, without the gold, or once it has looked ten times.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <quests.hpp>
#include <runewords.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    namespace areas = d2d::rules::level_ids;
    using d2d::autopilot::ClientAction;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kAssassin, "Alone", false, true, rng);
    Character hero;
    hero.name = "Alone";
    hero.character_class = d2d::d2s::kAssassin;
    hero.header = std::move(fresh.header);
    hero.stats = fresh.stats;
    hero.stats.values[d2d::d2s::kLevel] = 70;
    hero.stats.values[d2d::d2s::kStr] = 60;
    hero.expansion = true;
    hero.header.difficulty = { 0x04, 0x04, 0x80 };                 // Hell's first act
    for (int difficulty = 0; difficulty < 2; ++difficulty) {
        d2d::rules::quest::set(hero.header.quests[std::size_t(difficulty)], d2d::rules::EveQuest::kQuest, 0);
        for (std::size_t index = 0; index < 39; ++index) hero.header.waypoints[std::size_t(difficulty)][index >> 3] |= std::uint8_t(1 << (index & 7));
    }

    struct Trip { int games = 0, lowest = 2; bool worn = false; std::vector<int> played; };
    const auto pledged = [&](const World& world) {
        return std::ranges::any_of(world.lead().character.items, [](const d2d::d2s::Item& item) { return item.runeword && item.location == d2d::d2s::item_location::kEquipped; });
    };
    // Plays till the hero's back in Hell, or has stayed there for a while.
    const auto trip = [&](Character character, bool runes, int gold) {
        Trip made;
        character.stats.values[d2d::d2s::kGold] = 0;
        character.stats.values[d2d::d2s::kGoldBank] = gold;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        int difficulty = 2, next_id = 9000;
        for (; made.games < 40; ++made.games) {
            set_map_seed(*data, seed, difficulty);
            data->game_seed = std::uint32_t(seed + made.games);
            World world(&*data, -1, -1);
            world.enter(character);
            auto& lead = world.lead();
            world.act_as(lead);
            lead.autopiloted = true;
            if (made.games == 0 && runes)
                for (const char* code : { "r08", "r09", "r07" }) {
                    d2d::d2s::Item item;
                    item.id = ++next_id;
                    item.code = code;
                    item.quality = 2;
                    item.identified = true;
                    item.location = d2d::d2s::item_location::kStored;
                    item.panel = d2d::d2s::item_panel::kInventory;
                    const auto [column, row] = d2d::autopilot::room_in(world, d2d::d2s::item_panel::kInventory, item);
                    assert(column >= 0);
                    item.column = column;
                    item.row = row;
                    lead.character.items.push_back(std::move(item));
                }
            assert(data->map_seed == std::uint32_t(seed));
            auto action = ClientAction::none;
            std::uint32_t now = 1000;
            for (int tick = 0; tick < 6000 && action == ClientAction::none; ++tick) {
                const auto decision = brain.tick_party(world);
                world.act_as(lead);
                action = decision.action;
                if (!std::ranges::contains(areas::kActTowns, world.level->id)) break;           // off to fight
                std::vector<Order> orders;
                for (const auto& order : decision.commands) orders.push_back({ lead.id, order });
                world.tick(orders, now + kTickMs, now);
                now += kTickMs;
                world.act_as(lead);
            }
            made.worn = pledged(world);
            made.played.push_back(difficulty);
            if (action == ClientAction::none) break;
            difficulty += action == ClientAction::next_difficulty ? 1 : action == ClientAction::previous_difficulty ? -1 : 0;
            made.lowest = std::min(made.lowest, difficulty);
            character = d2d::autopilot::rejoining(world, difficulty);
            brain.new_game();
        }
        std::printf("%d games:", made.games);
        for (const int played : made.played) std::printf(" %d", played);
        std::printf(", runeword %s\n", made.worn ? "on" : "none");
        std::fflush(stdout);
        return made;
    };

    const auto bought = trip(hero, true, 120000);
    assert(bought.lowest == 0 && bought.worn && bought.played.back() == 2);
    const auto without = trip(hero, false, 120000);
    assert(without.lowest == 2 && !without.worn);
    const auto poor = trip(hero, true, 15000);
    assert(poor.lowest == 2 && !poor.worn);
    std::puts("OK: back to Normal for a shield");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_shield_trip: %s\n", error.what());
    return 1;
}
