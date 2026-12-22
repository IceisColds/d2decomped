// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// An offline party hero drinks from the bags when the belt has none of what's
// wanted (Brain::assist), as the leader does. A Necromancer's belt was full of
// healing potions, and the mana potions bought lay in the bags: next to no
// mana for most of an act, with a dozen of them carried.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <ds1.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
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
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(1, "Leader"));
    auto& guard = world.join(make(2, "Guard"));
    guard.offline_follower = true;
    const Level* moor = data->level(d2d::rules::level_ids::kBloodMoor);
    assert(moor);
    const auto [spot_x, spot_y] = moor->nearest_free(float(moor->ds1.width()) / 2, float(moor->ds1.height()) / 2);
    world.arrive(moor, spot_x, spot_y, "the moor");
    assert(!in_town(world.level));

    // The belt has only healing potions, the bags one of the other kind; then the other way round.
    for (const bool mana : { true, false }) {
        auto& items = guard.character.items;
        const auto healing = std::ranges::find_if(items, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_healing(item.code) || d2d::autopilot::is_mana(item.code); });
        assert(healing != items.end());
        d2d::d2s::Item potion = *healing;
        std::erase_if(items, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_healing(item.code) || d2d::autopilot::is_mana(item.code); });
        potion.code = mana ? "hp1" : "mp1";
        potion.location = d2d::d2s::item_location::kBelt;
        for (int column = 0; column < 4; ++column) {     // all of it: with one free, the bags' potion goes there first
            potion.id = 900010 + column;
            potion.column = column;
            items.push_back(potion);
        }
        potion.code = mana ? "mp1" : "hp1";
        potion.id = 900002;
        potion.location = d2d::d2s::item_location::kStored;
        potion.panel = d2d::d2s::item_panel::kInventory;
        potion.column = 5;
        potion.row = 0;
        items.push_back(std::move(potion));
        auto& stats = guard.character.stats.values;
        stats[d2d::d2s::kLife] = mana ? stats[d2d::d2s::kMaxLife] : stats[d2d::d2s::kMaxLife] / 3;
        stats[d2d::d2s::kMana] = mana ? 0 : stats[d2d::d2s::kMaxMana];

        d2d::autopilot::Brain helper;
        std::uint32_t now = 60 * kTickMs;
        const auto left = [&](int id) { return std::ranges::any_of(items, [&](const d2d::d2s::Item& item) { return item.id == id; }); };
        for (int tick = 0; tick < 25 && left(900002); ++tick, now += kTickMs) {
            world.fight.monsters.clear();
            std::vector<Order> orders;
            helper.assist(world, guard, orders);
            world.tick(orders, now + kTickMs, now);
        }
        std::printf("%s: the bags' potion %s, the belt's %s\n", mana ? "out of mana" : "hurt", left(900002) ? "left" : "drunk", left(900010) ? "left" : "drunk");
        std::fflush(stdout);
        assert(!left(900002));
        assert(left(900010));
    }
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_bag_potions: %s\n", error.what());
    return 1;
}
