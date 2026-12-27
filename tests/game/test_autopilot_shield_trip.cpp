// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Alex's: a hero in Hell with Ancients' Pledge's runes and no shield for them goes back to Normal's Lut Gholein and looks
// over Fara's plain ones, a new game each time, till one has three sockets, and comes back with the runeword on. The maps
// stay as they were. No trip without the runes, without the gold, or once it has looked ten times.
// Better still before Nightmare: one by Baal's body in Normal begins a new game for it, and with the only Ral kept for
// the guard's Insight, goes to the Countess for another. The word's worth is that of the furthest it
// has been, in Normal too: two parties went to and fro between the two for ever, short of runes in Nightmare only.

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
#include <array>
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

    struct Trip { int games = 0, lowest = 2; bool worn = false, leaves_with = false; std::string first, objective; std::vector<int> played; };
    const auto pledged = [&](const World& world) {
        return std::ranges::any_of(world.lead().character.items, [](const d2d::d2s::Item& item) { return item.runeword && item.location == d2d::d2s::item_location::kEquipped; });
    };
    // Plays till the hero's back in Hell, or has stayed there for a while.
    const auto trip = [&](Character character, std::vector<const char*> runes, int gold, bool by_baal = false) {
        Trip made;
        character.stats.values[d2d::d2s::kGold] = 0;
        character.stats.values[d2d::d2s::kGoldBank] = gold;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        int difficulty = by_baal ? 0 : 2, next_id = 9000;
        for (; made.games < 40; ++made.games) {
            set_map_seed(*data, seed, difficulty);
            data->game_seed = std::uint32_t(seed + made.games);
            World world(&*data, -1, -1);
            world.enter(character);
            auto& lead = world.lead();
            world.act_as(lead);
            lead.autopiloted = true;
            if (made.games == 0)
                for (const char* code : runes) {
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
            const bool in_chamber = by_baal && made.games == 0;
            if (in_chamber) {
                const auto chamber = data->level(areas::kWorldstoneChamber);
                assert(chamber);
                world.arrive(chamber, chamber->start.first, chamber->start.second, "the test");
                world.fight.monsters.clear();                    // his Baal is dead
                world.act_as(lead);
            }
            auto action = ClientAction::none;
            std::uint32_t now = 1000;
            for (int tick = 0; tick < 6000 && action == ClientAction::none; ++tick) {
                const auto decision = brain.tick_party(world);
                world.act_as(lead);
                action = decision.action;
                if (!in_chamber && !std::ranges::contains(areas::kActTowns, world.level->id)) break;           // off to fight
                std::vector<Order> orders;
                for (const auto& order : decision.commands) orders.push_back({ lead.id, order });
                world.tick(orders, now + kTickMs, now);
                now += kTickMs;
                world.act_as(lead);
            }
            made.worn = pledged(world);
            made.objective = brain.status().objective;
            if (action == ClientAction::next_difficulty && difficulty == 0) made.leaves_with = made.worn;
            made.played.push_back(difficulty);
            if (in_chamber) made.first = made.objective;
            if (action == ClientAction::none) break;
            difficulty += action == ClientAction::next_difficulty ? 1 : action == ClientAction::previous_difficulty ? -1 : 0;
            made.lowest = std::min(made.lowest, difficulty);
            character = d2d::autopilot::rejoining(world, difficulty);
            brain.new_game();
        }
        std::printf("%d games:", made.games);
        for (const int played : made.played) std::printf(" %d", played);
        std::printf(", runeword %s, first %s, last %s\n", made.worn ? "on" : "none", made.first.c_str(), made.objective.c_str());
        std::fflush(stdout);
        return made;
    };

    const std::vector<const char*> pledge{ "r08", "r09", "r07" };
    const auto bought = trip(hero, pledge, 120000);
    assert(bought.lowest == 0 && bought.worn && bought.played.back() == 2);
    const auto without = trip(hero, {}, 120000);
    assert(without.lowest == 2 && !without.worn);
    const auto poor = trip(hero, pledge, 15000);
    assert(poor.lowest == 2 && !poor.worn);
    std::puts("OK: back to Normal for a shield");

    auto done = hero;                                             // Normal's Baal just killed; the purse dresses it as well
    done.stats.values[d2d::d2s::kLevel] = 38;
    done.header.difficulty = { 0x84, 0x00, 0x00 };
    done.header.quests[1] = {};
    done.header.waypoints[1] = {};
    const auto ahead = trip(done, pledge, 200000, true);
    assert(ahead.leaves_with && ahead.first == "Run done: a new game" && ahead.played.front() == 0 && ahead.played.back() == 1);
    const auto bare = trip(done, {}, 200000, true);
    assert(!bare.leaves_with && bare.first != "Run done: a new game" && bare.played.back() == 1);        // no trip
    data->rules.ladder_runewords = true;                          // Insight's Ral and Tal are kept
    const auto short_of_one = trip(done, pledge, 200000, true);
    assert(short_of_one.played.back() == 0 && short_of_one.objective == "Countess");
    const auto enough = trip(done, { "r08", "r09", "r07", "r08", "r07" }, 200000, true);
    assert(enough.leaves_with && enough.played.back() == 1);
    std::puts("OK: a shield before Nightmare, and a Ral for it first");

    // A shield of much life: the runeword's resistances are worth more than it from Nightmare on.
    auto torn = hero;
    d2d::d2s::Item worn;
    worn.id = 8000;
    worn.code = "lrg";
    worn.quality = 4;
    worn.identified = true;
    worn.location = d2d::d2s::item_location::kEquipped;
    worn.slot = d2d::d2s::body_location::kLeftArm;
    worn.props.push_back({ .stat = d2d::d2s::kMaxLife, .value = 170 });
    std::erase_if(torn.items, [](const auto& item) { return item.location == d2d::d2s::item_location::kEquipped && item.slot == d2d::d2s::body_location::kLeftArm; });
    torn.items.push_back(std::move(worn));
    int next_id = 9500;
    for (const char* code : { "r07", "r08", "r09" }) {
        auto& rune = torn.items.emplace_back();
        rune.id = ++next_id;
        rune.code = code;
        rune.quality = 2;
        rune.identified = true;
        rune.location = d2d::d2s::item_location::kStored;
        rune.panel = d2d::d2s::item_panel::kStash;
    }
    torn.panel = panel_stats(*data, torn.header, torn.items, torn.stats);
    const auto short_in = [&](std::array<std::uint8_t, 3> difficulty) {
        auto there = torn;
        there.header.difficulty = difficulty;
        World world(&*data, -1, -1);
        world.enter(std::move(there));
        world.lead().autopiloted = true;
        world.act_as(world.lead());
        const bool low = d2d::autopilot::pledge_low_runes_short(world), shield = d2d::autopilot::shield_base_short(world);
        std::printf("runes short %d, shield short %d\n", int(low), int(shield));
        std::fflush(stdout);
        return std::pair{ low, shield };
    };
    const auto in_nightmare = short_in({ 0x04, 0x84, 0x00 }), in_normal = short_in({ 0x84, 0x04, 0x00 });
    assert(in_nightmare.first);
    assert(in_nightmare == in_normal);
    std::puts("OK: short of the same in Normal as in Nightmare");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_shield_trip: %s\n", error.what());
    return 1;
}
