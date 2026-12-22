// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A follower of the offline party takes its own quest rewards (d2d's own: game.exe has no offline
// party): it hears out a townsman the leader is done with, reads its Book of Skill, and has Akara
// reset points in the wrong places, which the leader comes back to the camp for.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <quests.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <vector>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    namespace quest = d2d::rules::quest;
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
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(1, "Leader"));
    world.join(make(3, "Guard")).offline_follower = true;
    auto& guard = *world.players.back();
    constexpr int kDen = d2d::rules::DenQuest::kQuest, kRadament = d2d::rules::RadamentQuest::kQuest;
    quest::set(world.lead().character.header.quests[0], kDen, 0);
    auto& bits = guard.character.header.quests[0];
    quest::set(bits, kDen, 1);
    quest::set(bits, kRadament, 5);
    const auto& paladin = data->skills.class_ids[3];
    const auto points = [&](const char* name) -> auto& {
        const auto found = std::ranges::find(paladin, data->skills.by_name.at(name));
        assert(found != paladin.end());
        return guard.character.stats.skills[std::size_t(found - paladin.begin())];
    };
    guard.character.stats.values[d2d::d2s::kLevel] = 24;
    points("Might") = 1;
    points("Holy Fire") = 18;
    auto& book = guard.character.items.emplace_back();
    book.id = 9001;
    book.code = "ass";
    book.identified = true;
    book.location = d2d::d2s::item_location::kStored;
    book.panel = d2d::d2s::item_panel::kInventory;
    book.column = 9;

    // From Lut Gholein, by waypoint (0 the camp's, 9 its own).
    for (const auto& player : world.players) {
        player->character.header.waypoints[0][0] |= 1;
        player->character.header.waypoints[0][1] |= 2;
    }
    const Level* lut = data->level(d2d::rules::level_ids::kLutGholein);
    assert(lut);
    world.arrive(lut, lut->start.first, lut->start.second, "the test");
    d2d::autopilot::Brain runner, helper;
    runner.set_enabled(true);
    std::uint32_t now = 60 * kTickMs;
    int tick = 0;
    for (; tick < 6000 && points("Holy Fire") > 1; ++tick) {
        auto decision = runner.tick_party(world);
        std::vector<Order> orders;
        for (auto& command : decision.commands) orders.push_back({ world.lead().id, std::move(command) });
        helper.assist(world, guard, orders);
        world.tick(orders, now + kTickMs, now);
        now += kTickMs;
    }
    int spent = int(guard.character.stats.get(d2d::d2s::kSkillPts));
    for (const auto level : guard.character.stats.skills) spent += level;
    std::printf("after %d ticks in %s: Holy Fire %d, %d skill points in all\n", tick, world.level->name.c_str(), int(points("Holy Fire")), spent);
    assert(points("Holy Fire") <= 1);
    assert(spent == 1 + 18 + 2);                             // the Den's point and the book's too
    assert(quest::bit(bits, kDen, 0) && !quest::bit(bits, d2d::rules::kRespecQuest, 1));
    assert(world.actor == &world.lead());
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_own_rewards: %s\n", error.what());
    return 1;
}
