// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Where only teleport pads lead on, the autopilot takes them (d2d's own): one Arcane Sanctuary in four has the Summoner
// on such an arm, and the leader stood at the end of the floor till a new game, 149 times over on map 7102.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <monster_ids.hpp>
#include <object_ids.hpp>
#include <quests.hpp>
#include <route.hpp>
#include <world.hpp>

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int kFirstMap = 7102, kMostTicks = 2500;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, kFirstMap);
    assert(data);
    const auto find = [&](const Level& level) {
        const auto summoner = d2d::autopilot::placed_monster(*data, level, d2d::rules::monster_ids::kSummoner);
        const auto way_in = d2d::autopilot::placed_operate(*data, level, d2d::rules::operate_fn::kWaypoint, 0.f, 0.f);
        assert(summoner && way_in);
        return std::pair{ *way_in, *summoner };
    };

    // Whichever arm he's on, by pads where the floor ends.
    d2d::autopilot::PathFinder finder;
    int by_pad = 0, on_foot = 0;
    for (const std::uint32_t map : { 1U, 2U, 3U, 8U, 21U, 24U, 31U, 53U }) {
        set_map_seed(*data, map, 0);
        const auto* level = data->level(d2d::rules::level_ids::kArcaneSanctuary);
        assert(level);
        auto [spot, goal] = find(*level);
        int pads = 0;
        while (const auto pad = finder.pad_towards(*data, *level, spot.first, spot.second, goal.first, goal.second, 3.f)) {
            assert(finder.to_spot(*level, spot.first, spot.second, pad->spot.first, pad->spot.second, d2d::autopilot::PathFinder::kPadReach).reached);
            spot = level->nearest_free(pad->other.first, pad->other.second);
            assert(++pads < 20);
        }
        assert(finder.to_spot(*level, spot.first, spot.second, goal.first, goal.second, 3.f).reached);
        std::printf("map %u: %d pads\n", unsigned(map), pads);
        ++(pads > 0 ? by_pad : on_foot);
    }
    assert(by_pad >= 4 && on_foot >= 4);

    // The leader goes all the way on the map that held one up.
    set_map_seed(*data, kFirstMap, 0);
    d2d::rules::Rng rng(kFirstMap);
    auto fresh = new_character(*data, d2d::d2s::kSorceress, "Leader", false, true, rng);
    Character character;
    character.name = "Leader";
    character.character_class = d2d::d2s::kSorceress;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    character.stats.values[d2d::d2s::kLevel] = 30;
    character.stats.values[d2d::d2s::kGold] = 5000;
    for (int potion = 0; potion < 4; ++potion) {
        auto& drink = character.items.emplace_back();
        drink.code = "hp3";
        drink.location = d2d::d2s::item_location::kStored;
        drink.panel = d2d::d2s::item_panel::kInventory;
        drink.column = 9;
        drink.row = potion;
    }
    for (int quest = 0; quest < d2d::rules::SummonerQuest::kQuest; ++quest) d2d::rules::quest::set(character.header.quests[0], quest, 0);
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = true;
    character.expansion = true;
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    const auto* sanctuary = data->level(d2d::rules::level_ids::kArcaneSanctuary);
    assert(sanctuary);
    const auto [way_in, goal] = find(*sanctuary);
    const auto [start_x, start_y] = sanctuary->nearest_free(way_in.first, way_in.second);
    world.arrive(sanctuary, start_x, start_y, "the test");
    auto& lead = world.lead();
    d2d::autopilot::Brain brain;
    brain.set_enabled(true);
    std::uint32_t now = 1000;
    // Over a gap by the way lies a potion she can't get to, with a new id whenever its room wakes.
    d2d::d2s::Item potion;
    potion.code = "mp2";
    world.act_as(lead);
    world.loot.place(std::move(potion), 80.7f, 109.9f, now);
    assert(world.loot.ground.size() == 1);
    int ticks = 0;
    const auto off = [&] { return std::hypot(float(lead.player.x) - goal.first, float(lead.player.y) - goal.second); };
    for (; ticks < kMostTicks && off() > 6.f; ++ticks, now += kTickMs) {
        world.fight.monsters.clear();
        if (ticks % 100 == 99 && !world.loot.ground.empty()) world.loot.ground.front().id = world.loot.ground.front().item.id = world.loot.next_id++;
        lead.character.stats.values[d2d::d2s::kLife] = lead.character.stats.get(d2d::d2s::kMaxLife);
        auto decision = brain.tick_party(world);
        if (ticks % 500 == 0) std::printf("%d: %s at %.1f %.1f\n", ticks, std::string(decision.status.objective).c_str(), double(lead.player.x), double(lead.player.y));
        assert(decision.action == d2d::autopilot::ClientAction::none);
        std::vector<Order> orders;
        for (auto& command : decision.commands) orders.push_back({ lead.id, std::move(command) });
        world.tick(orders, now + kTickMs, now);
        assert(world.level == sanctuary);
    }
    std::printf("%d ticks, %.1f cells off\n", ticks, double(off()));
    assert(ticks < kMostTicks);
    // Its waypoint is where she came in. Not lit for the level the errand itself is on, an escape from there cost the
    // three cellars again.
    assert(d2d::autopilot::waypoint_lit(world, d2d::rules::level_ids::kArcaneSanctuary));
    std::puts("OK: over the pads to the Summoner");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_pads: %s\n", error.what());
    return 1;
}
