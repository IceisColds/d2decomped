// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party keeps its gear in shape (d2d's own: game.exe has no offline party): the leader
// takes the party to the smith when a follower's gear is worn, its bank lends in town what the
// follower lacks, and a trip for potions stops at the smith's too. A broken spear isn't laid down
// for a shield, and a Paladin's gear is a caster's once it has Blessed Hammer.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <ds1.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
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
    const auto wearing = [](const d2d::d2s::Item& item) { return item.location == d2d::d2s::item_location::kEquipped && item.max_durability > 0; };
    const auto wear_out = [&](World::Player& hero) {
        for (auto& item : hero.character.items)
            if (wearing(item)) item.durability = 0;
    };
    const auto mended = [&](const World::Player& hero) {
        return std::ranges::any_of(hero.character.items, wearing)
            && std::ranges::all_of(hero.character.items, [&](const d2d::d2s::Item& item) { return !wearing(item) || item.durability == item.max_durability; });
    };
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(1, "Leader"));
    world.join(make(3, "Guard")).offline_follower = true;
    auto& guard = *world.players.back();
    auto& purse = world.lead().character.stats.values;
    purse[d2d::d2s::kGold] = 0;
    purse[d2d::d2s::kGoldBank] = 20000;
    guard.character.stats.values[d2d::d2s::kGold] = 0;
    std::vector<int> own;
    for (const auto& item : guard.character.items)
        if (wearing(item)) own.push_back(item.id);
    wear_out(guard);
    // It may buy a new piece in place of a broken one: a piece of its own mended, and nothing worn a smith would mend.
    const auto served = [&] {
        return std::ranges::any_of(guard.character.items, [&](const d2d::d2s::Item& item) { return wearing(item) && std::ranges::contains(own, item.id) && item.durability == item.max_durability; })
            && std::ranges::all_of(guard.character.items, [&](const d2d::d2s::Item& item) { return !wearing(item) || item.durability * 4 >= item.max_durability * 3; });
    };

    d2d::autopilot::Brain runner, helper;
    runner.set_enabled(true);
    std::uint32_t now = 60 * kTickMs;
    for (int tick = 0; tick < 2000 && in_town(world.level) && !served(); ++tick) {
        auto decision = runner.tick_party(world);
        std::vector<Order> orders;
        for (auto& command : decision.commands) orders.push_back({ world.lead().id, std::move(command) });
        helper.assist(world, guard, orders);
        world.tick(orders, now + kTickMs, now);
        now += kTickMs;
    }
    std::printf("in town: mended %d, the leader's bank %lld\n", int(served()), static_cast<long long>(purse[d2d::d2s::kGoldBank]));
    assert(served() && purse[d2d::d2s::kGoldBank] < 20000);

    // Away, on a trip of its own.
    const Level* moor = data->level(d2d::rules::level_ids::kBloodMoor);
    assert(moor);
    world.act_as(world.lead());
    const auto [spot_x, spot_y] = moor->nearest_free(float(moor->ds1.width()) / 2, float(moor->ds1.height()) / 2);
    world.arrive(moor, spot_x, spot_y, "the moor");
    wear_out(guard);
    guard.character.stats.values[d2d::d2s::kGold] = 5000;
    std::erase_if(guard.character.items, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_potion(item.code); });
    world.act_as(guard);
    assert(d2d::autopilot::worn_down(world) && d2d::autopilot::supply_run(world));
    assert(mended(guard) && !d2d::autopilot::worn_down(world));

    // Potions enough and its weapon about to break: it goes for that alone.
    world.act_as(guard);
    guard.away_until = 0;
    const auto weapon = std::ranges::find_if(guard.character.items, [](const d2d::d2s::Item& item) {
        return item.location == d2d::d2s::item_location::kEquipped && item.slot == d2d::d2s::body_location::kRightArm; });
    assert(weapon != guard.character.items.end() && !d2d::autopilot::short_of_potions(world) && !d2d::autopilot::weapon_failing(world));
    weapon->durability = weapon->max_durability / 5;
    assert(d2d::autopilot::weapon_failing(world));
    weapon->ethereal = true;                                   // no smith takes it
    assert(!d2d::autopilot::weapon_failing(world));
    weapon->ethereal = false;
    guard.character.stats.values[d2d::d2s::kGold] = 5000;
    assert(d2d::autopilot::supply_run(world) && !d2d::autopilot::weapon_failing(world));

    // Blessed Hammer, not the level, makes a Paladin a caster.
    guard.character.stats.values[d2d::d2s::kLevel] = 30;
    assert(!d2d::autopilot::casts_spells(world));
    const auto& paladin = data->skills.class_ids[3];
    const auto hammer = std::ranges::find(paladin, data->skills.by_name.at("Blessed Hammer"));
    assert(hammer != paladin.end());
    guard.character.stats.skills[std::size_t(hammer - paladin.begin())] = 1;
    assert(d2d::autopilot::casts_spells(world));

    // An Amazon's broken spear, and a shield in the bags.
    auto& amazon = world.join(make(0, "Spear"));
    amazon.offline_follower = true;
    world.act_as(amazon);
    amazon.character.items.clear();
    auto& stats = amazon.character.stats.values;
    stats[d2d::d2s::kStr] = stats[d2d::d2s::kDex] = 100;
    stats[d2d::d2s::kLevel] = 25;
    const auto carry = [&](int id, const char* code, int location, int slot) {
        auto& item = amazon.character.items.emplace_back();
        item.id = id;
        item.code = code;
        item.quality = 2;
        item.identified = true;
        item.durability = item.max_durability = 30;
        item.location = location;
        item.slot = slot;
        if (location == d2d::d2s::item_location::kStored) item.panel = d2d::d2s::item_panel::kInventory;
    };
    carry(9001, "spr", d2d::d2s::item_location::kEquipped, d2d::d2s::body_location::kRightArm);
    amazon.character.items.front().durability = 0;
    carry(9002, "bsh", d2d::d2s::item_location::kStored, 0);
    amazon.character.items.back().defense = 30;
    assert(d2d::autopilot::fate_of(world, amazon.character.items.back()) != d2d::autopilot::ItemFate::wear);

    // The broken one can't be mended (ethereal): with less gold than gear's reserve, another off the shelf.
    auto& broken = amazon.character.items.front();
    broken.ethereal = true;
    auto& store = world.lead().store;
    store = {};
    store.npc = 0;
    auto& shelf = store.tabs[1].emplace_back(broken);
    shelf.id = 9100;
    shelf.ethereal = false;
    shelf.durability = shelf.max_durability;
    stats[d2d::d2s::kGold] = 4000;
    stats[d2d::d2s::kGoldBank] = 0;
    assert(d2d::autopilot::party_gear_want(d2d::autopilot::snapshot_from(world)) == shelf.id);
    amazon.character.items.front().durability = amazon.character.items.front().max_durability;
    assert(d2d::autopilot::party_gear_want(d2d::autopilot::snapshot_from(world)) < 0);
    std::printf("party_repairs: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_repairs: %s\n", error.what());
    return 1;
}
