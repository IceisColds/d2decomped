// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party and Prison of Ice (d2d's own: game.exe has no offline party): Malah's Potion picked up
// though it fell from full bags, as she gives one a game, her Scroll of Resistance too, and read; and the way to frozen Anya taken from the river's
// marker before she's made there.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <ds1.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <quests.hpp>
#include <quests_act5.hpp>
#include <route.hpp>
#include <world.hpp>

#include <algorithm>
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

using namespace d2d::game;
namespace quest = d2d::rules::quest;
using d2d::rules::PrisonQuest;

int main() try {
    namespace fs = std::filesystem;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660, level = 30;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kSorceress, "Leader", false, true, rng);
    Character character;
    character.name = "Leader";
    character.character_class = d2d::d2s::kSorceress;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.stats.values[d2d::d2s::kLevel] = level;
    character.stats.values[d2d::d2s::kGoldBank] = 100000;        // not broke: it would earn some first
    character.items = std::move(fresh.items);
    character.fresh = true;
    character.expansion = true;
    auto& bits = character.header.quests[0];
    for (int done = 1; done < PrisonQuest::kQuest; ++done) {
        quest::set(bits, done, 0);
        quest::set(bits, done, 13);
    }
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(character);
    auto& lead = world.lead();
    const auto arrive = [&](int level_id) {
        const Level* there = data->level(level_id);
        assert(there);
        const auto [spot_x, spot_y] = there->nearest_free(there->start.first, there->start.second);
        world.arrive(there, spot_x, spot_y, "the test");
    };

    // Bags full of potions: hers falls, and is picked up for one of them.
    arrive(d2d::rules::level_ids::kHarrogath);
    std::uint32_t now = 60 * kTickMs;
    for (int potion = 0; potion < 80; ++potion) world.give_item("hp1", now);
    world.loot.ground.clear();
    world.prison.state = 4;                            // Anya has asked for it
    world.prison.potions = 1;
    world.give_item(PrisonQuest::kPotionCode, now);
    assert(!world.carries(PrisonQuest::kPotionCode));
    assert(std::ranges::any_of(world.loot.ground, [](const auto& lying) { return lying.item.code == PrisonQuest::kPotionCode; }));
    d2d::autopilot::Brain brain;
    brain.set_enabled(true);
    bool restarted = false;
    std::string doing;
    for (int tick = 0; tick < 3000 && !restarted && !world.carries(PrisonQuest::kPotionCode); ++tick) {
        auto decision = brain.tick(d2d::autopilot::snapshot_from(world));
        if (decision.status.objective != doing) std::printf("%s\n", (doing = decision.status.objective).c_str());
        restarted = decision.action != d2d::autopilot::ClientAction::none;
        std::vector<Order> orders;
        for (auto& command : decision.commands) orders.push_back({ lead.id, std::move(command) });
        world.tick(orders, now + kTickMs, now);
        now += kTickMs;
    }
    assert(!restarted && world.carries(PrisonQuest::kPotionCode));
    std::puts("OK: Malah's Potion picked up off the ground");

    // Her scroll the same, and she reads it.
    auto& words = lead.character.header.quests[0];
    const auto carried = lead.character.items;          // the potion among them
    for (int potion = 0; potion < 80; ++potion) world.give_item("hp1", now);
    world.loot.ground.clear();
    quest::set(words, PrisonQuest::kQuest, 1);         // Anya's thawed, Malah has thanked her
    quest::set(words, PrisonQuest::kQuest, 8);
    world.give_item(PrisonQuest::kScrollCode, now);
    assert(!world.carries(PrisonQuest::kScrollCode) && !quest::bit(words, PrisonQuest::kQuest, 7));
    for (int tick = 0; tick < 1500 && !quest::bit(words, PrisonQuest::kQuest, 7); ++tick) {
        auto decision = brain.tick(d2d::autopilot::snapshot_from(world));
        std::vector<Order> orders;
        for (auto& command : decision.commands) orders.push_back({ lead.id, std::move(command) });
        world.tick(orders, now + kTickMs, now);
        now += kTickMs;
    }
    assert(quest::bit(words, PrisonQuest::kQuest, 7));
    std::puts("OK: the Scroll of Resistance picked up and read");
    lead.character.items = carried;
    quest::set(words, PrisonQuest::kQuest, 1, false);
    quest::set(words, PrisonQuest::kQuest, 7, false);
    quest::set(words, PrisonQuest::kQuest, 8, false);

    // On the river: straight to the marker, though nothing is there yet.
    arrive(d2d::rules::level_ids::kFrozenRiver);
    const auto marker = d2d::autopilot::placed_object(*world.level, PrisonQuest::kRiverMarker);
    assert(marker && !d2d::autopilot::placed_object(*world.level, PrisonQuest::kFana));
    const auto off = [&] { return std::hypot(marker->first - float(lead.player.x), marker->second - float(lead.player.y)); };
    const float began = off();
    brain.new_game();
    int ticks = 0;
    for (; ticks < 4000 && off() > 6.f; ++ticks) {
        world.fight.monsters.clear();                  // the way alone
        auto decision = brain.tick(d2d::autopilot::snapshot_from(world));
        if (decision.status.objective != doing) std::printf("%s\n", (doing = decision.status.objective).c_str());
        std::vector<Order> orders;
        for (auto& command : decision.commands) orders.push_back({ lead.id, std::move(command) });
        world.tick(orders, now + kTickMs, now);
        now += kTickMs;
    }
    std::printf("%.0f cells off, there in %d ticks\n", double(began), ticks);
    assert(off() <= 6.f && ticks < 1600);
    std::puts("OK: straight to frozen Anya");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_anya: %s\n", error.what());
    return 1;
}
