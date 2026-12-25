// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Fought over a border into a corner of the next level with no way on, the autopilot goes back and comes in by another
// way, where the way on is stairs as where it's a border (d2d's own): it gave up at once, and began a new game.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <quests.hpp>
#include <route.hpp>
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

namespace fs = std::filesystem;
using namespace d2d::game;
namespace ids = d2d::rules::level_ids;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int kMap = 7, kMostTicks = 3000, kGreatMarsh = 77, kFlayerDungeon = 88;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, kMap);
    assert(data);
    set_map_seed(*data, kMap, 0);
    d2d::rules::Rng rng(kMap);
    auto fresh = new_character(*data, d2d::d2s::kBarbarian, "Leader", false, true, rng);
    Character character;
    character.name = "Leader";
    character.character_class = d2d::d2s::kBarbarian;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    character.stats.values[d2d::d2s::kLevel] = 30;
    character.stats.values[d2d::d2s::kGold] = 5000;
    character.stats.values[d2d::d2s::kMaxLife] = character.stats.values[d2d::d2s::kLife] = 900 << 8;
    for (int potion = 0; potion < 8; ++potion) {
        auto& drink = character.items.emplace_back();
        drink.id = 9000 + potion;
        drink.code = potion < 4 ? "hp3" : "mp3";
        drink.location = d2d::d2s::item_location::kStored;
        drink.panel = d2d::d2s::item_panel::kInventory;
        drink.column = 8 + potion / 4;
        drink.row = potion % 4;
    }
    auto& eye = character.items.emplace_back();                     // the Brain is next, down the Flayer Dungeon
    eye.id = 9010;
    eye.code = "qey";
    eye.location = d2d::d2s::item_location::kStored;
    eye.panel = d2d::d2s::item_panel::kInventory;
    eye.column = 7;
    for (int quest = 0; quest <= 16; ++quest) d2d::rules::quest::set(character.header.quests[0], quest, 0);
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = true;
    character.expansion = true;
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    static_cast<void>(data->level(kGreatMarsh));
    const auto* jungle = data->level(ids::kFlayerJungle);
    static_cast<void>(data->level(kFlayerDungeon));
    assert(jungle);
    const auto [start_x, start_y] = jungle->nearest_free(10.9f, 168.9f);
    const auto stairs = std::ranges::find(jungle->warps, kFlayerDungeon, &LevelWarp::destination);
    d2d::autopilot::PathFinder finder;
    assert(stairs != jungle->warps.end() && !finder.to_warp(*jungle, start_x, start_y, *stairs).reached);       // a corner of its own
    world.arrive(jungle, start_x, start_y, "the test");

    auto& lead = world.lead();
    d2d::autopilot::Brain brain;
    brain.set_enabled(true);
    std::uint32_t now = 1000;
    int ticks = 0;
    bool reached = false, began_again = false;
    for (; ticks < kMostTicks && !reached && !began_again; ++ticks, now += kTickMs) {
        world.fight.monsters.clear();
        lead.character.stats.values[d2d::d2s::kLife] = lead.character.stats.get(d2d::d2s::kMaxLife);
        auto decision = brain.tick_party(world);
        if (ticks % 250 == 0) std::printf("%d: %s on %d at %.1f %.1f\n", ticks, std::string(decision.status.objective).c_str(), world.level->id, double(lead.player.x), double(lead.player.y));
        began_again = decision.action != d2d::autopilot::ClientAction::none;
        std::vector<Order> orders;
        for (auto& command : decision.commands) orders.push_back({ lead.id, std::move(command) });
        world.tick(orders, now + kTickMs, now);
        reached = world.level == jungle && finder.to_warp(*jungle, float(lead.player.x), float(lead.player.y), *stairs).reached;
    }
    std::printf("after %d ticks: out of the corner %d, began a new game %d\n", ticks, int(reached), int(began_again));
    std::fflush(stdout);
    assert(reached && !began_again);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_pocket: %s\n", error.what());
    return 1;
}
