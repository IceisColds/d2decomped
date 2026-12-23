// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party's gold (d2d's own: game.exe has no offline party): in town all but a trip's worth goes to the
// stash, the followers' too, where no death takes it; and a party with no potions and no gold for any earns some
// before the story goes on.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <quests.hpp>
#include <sharing.hpp>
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
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660, level = 25;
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
        character.stats.values[d2d::d2s::kLevel] = level;
        character.items = std::move(fresh.items);
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kSorceress, "Leader"));
    world.join(make(d2d::d2s::kPaladin, "Guard")).offline_follower = true;
    auto& lead = world.lead();
    auto& guard = *world.players.back();
    auto& purse = lead.character.stats.values;
    auto& theirs = guard.character.stats.values;
    purse[d2d::d2s::kGoldBank] = theirs[d2d::d2s::kGoldBank] = 0;

    // Only what's over a trip's worth, two for the leader, and only if it's worth the walk.
    constexpr std::int64_t trip = 600 + level * 60;
    const auto spare = [&](World::Player& hero, std::int64_t gold) {
        hero.character.stats.values[d2d::d2s::kGold] = gold;
        world.act_as(hero);
        const auto over = d2d::autopilot::spare_gold(world);
        world.act_as(lead);
        return over;
    };
    assert(spare(guard, trip + 400) == 0 && spare(guard, trip + 700) == 700);
    assert(spare(lead, trip + 700) == 0 && spare(lead, 2 * trip + 700) == 700);

    std::uint32_t now = 60 * kTickMs;
    d2d::autopilot::Brain runner, helper;
    runner.set_enabled(true);
    bool stopped = false;
    const auto play = [&](int ticks, auto&& till) {
        for (int tick = 0; tick < ticks && in_town(world.level) && !till(); ++tick) {
            auto decision = runner.tick_party(world);
            stopped |= decision.status.objective == "Stash";
            std::vector<Order> orders;
            for (auto& command : decision.commands) orders.push_back({ lead.id, std::move(command) });
            helper.assist(world, guard, orders);
            world.tick(orders, now + kTickMs, now);
            now += kTickMs;
        }
    };
    // The follower's on its way past, then the leader's own, which it stops there for.
    purse[d2d::d2s::kGold] = 2 * trip;
    theirs[d2d::d2s::kGold] = 20000;
    assert(d2d::autopilot::party_spare_gold(world));
    play(3000, [&] { return theirs[d2d::d2s::kGoldBank] > 0; });
    std::printf("the follower: %lld carried, %lld stashed\n", static_cast<long long>(theirs[d2d::d2s::kGold]), static_cast<long long>(theirs[d2d::d2s::kGoldBank]));
    assert(theirs[d2d::d2s::kGoldBank] > 10000 && theirs[d2d::d2s::kGold] <= trip + 500);
    assert(!d2d::autopilot::party_spare_gold(world));
    purse[d2d::d2s::kGold] = 20000;
    runner.new_game();
    play(3000, [&] { return purse[d2d::d2s::kGoldBank] > 0; });
    std::printf("the leader: %lld carried, %lld stashed\n", static_cast<long long>(purse[d2d::d2s::kGold]), static_cast<long long>(purse[d2d::d2s::kGoldBank]));
    assert(stopped && purse[d2d::d2s::kGoldBank] > 5000 && purse[d2d::d2s::kGold] <= 2 * trip + 500);
    std::puts("OK: gold goes to the stash");

    // Broke and dry: gold first, till there's enough of it.
    const auto objective = [&](d2d::autopilot::Brain& brain, std::int64_t gold) {
        for (auto* gold_of : { &purse, &theirs }) {
            (*gold_of)[d2d::d2s::kGold] = gold;
            (*gold_of)[d2d::d2s::kGoldBank] = 0;
        }
        return brain.tick_party(world).status.objective;
    };
    const Level* moor = data->level(d2d::rules::level_ids::kBloodMoor);
    assert(moor);
    world.arrive(moor, moor->start.first, moor->start.second, "the moor");
    d2d::rules::quest::set(lead.character.header.quests[0], d2d::rules::DenQuest::kQuest, 2);   // the Den is given: no one to talk to first
    const auto stocked = lead.character.items;
    for (const auto& hero : world.players)
        std::erase_if(hero->character.items, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_potion(item.code); });
    d2d::autopilot::Brain broke, able;
    broke.set_enabled(true);
    able.set_enabled(true);
    assert(objective(broke, 100) == "Earning gold");
    lead.character.items = stocked;                    // with potions again, so not on the way to town for some
    assert(std::ranges::any_of(stocked, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_potion(item.code); }));
    assert(objective(able, 1500) == "Den of Evil" && objective(broke, 1500) == "Earning gold");
    assert(objective(broke, 3000) == "Den of Evil");
    std::puts("OK: a broke party earns gold first");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_gold: %s\n", error.what());
    return 1;
}
