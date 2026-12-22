// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// An offline follower out of potions can take a nearby follower's spare.
// The donor keeps enough for itself. No shopping, portals or free potions.
// The leader gives its spares while the autopilot plays it, never a player's own.

#include <autopilot.hpp>
#include <character_store.hpp>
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
    auto& donor = world.join(make(1, "Donor"));
    auto& receiver = world.join(make(2, "Receiver"));
    donor.offline_follower = receiver.offline_follower = true;
    const auto* field = data->level(d2d::rules::level_ids::kBloodMoor);
    assert(field);
    world.arrive(field, field->start.first, field->start.second, "Blood Moor");
    world.act_as(world.lead());
    auto& items = donor.character.items;
    const auto model = std::ranges::find_if(items, [](const auto& item) { return d2d::autopilot::is_healing(item.code); });
    assert(model != items.end());
    auto potion = *model;
    potion.location = d2d::d2s::item_location::kStored;
    potion.panel = d2d::d2s::item_panel::kInventory;
    d2d::autopilot::Brain helper, other;
    const auto assist = [&] {
        std::vector<Order> orders;
        helper.assist(world, receiver, orders);
        assert(world.actor == &world.lead());
        return orders.empty();
    };
    for (const bool healing : { true, false }) {
        items.clear();
        receiver.character.items.clear();
        potion.code = healing ? "hp1" : "mp1";
        for (int index = 0; index < 6; ++index) {
            potion.id = 100 + index;
            potion.column = index;
            items.push_back(potion);
        }
        donor.player.y = receiver.player.y;
        donor.player.x = receiver.player.x + 6.f;
        assist();
        assert(items.size() == 6);
        donor.player.x = receiver.player.x;
        donor.ghost = true;
        assist();
        assert(items.size() == 6);
        donor.ghost = false;
        const bool idle = assist();
        const auto& received = receiver.character.items;
        assert(idle && items.size() == 5 && received.size() == 1);
        const int first = received.front().id;
        assert(received.front().code == potion.code && first >= 100 && first < 106);
        assert(std::ranges::find(items, first, &d2d::d2s::Item::id) == items.end());
        assist();
        assert(items.size() == 4 && received.size() == 2);
        assist();
        assert(items.size() == 4 && received.size() == 2);

        // Three is half the six mana potions wanted and half of five heals rounded up.
        items.pop_back();
        receiver.character.items.pop_back();
        assist();
        assert(items.size() == 3 && received.size() == 1);
        auto& leader_items = world.lead().character.items;
        leader_items = items;
        items.clear();
        receiver.character.items.clear();
        for (int index = 0; index < 6; ++index) {
            potion.id = 200 + index;
            potion.column = index;
            if (index > 2) leader_items.push_back(potion);
        }
        world.lead().player.x = receiver.player.x;
        world.lead().player.y = receiver.player.y;
        donor.ghost = true;                    // out of potions too: one at a time, and it would be first
        d2d::autopilot::Brain driver;
        assist();
        static_cast<void>(driver.tick_party(world));
        assert(leader_items.size() == 6 && received.empty());        // a player leads: theirs stay theirs
        driver.set_enabled(true);
        static_cast<void>(driver.tick_party(world));
        assert(leader_items.size() == 5 && received.size() == 1 && world.actor == &world.lead());
        donor.ghost = false;
        items.assign(leader_items.begin(), leader_items.begin() + 3);
        receiver.character.items.front().id = first;
        leader_items.clear();
        items.resize(1);
        const int kept = items.front().id;
        for (int tick = 0; tick < 6; ++tick) {
            std::vector<Order> orders;
            other.assist(world, donor, orders);
            assist();
            assert(items.size() == 1 && received.size() == 1);
            assert(items.front().id == kept && received.front().id == first);
        }
    }
    // The leader lends a dry follower with no gold a trip's worth, and keeps as much.
    const auto purse = [](World::Player& hero) -> std::int64_t& { return hero.character.stats.values[d2d::d2s::kGold]; };
    for (const auto& player : world.players) { player->character.items.clear(); purse(*player) = 0; }
    donor.ghost = true;
    const auto lend = [&](std::int64_t has, bool played) {
        purse(world.lead()) = has;
        purse(receiver) = 0;
        d2d::autopilot::Brain driver;
        driver.set_enabled(played);
        for (int tick = 0; tick < 25; ++tick) static_cast<void>(driver.tick_party(world));
        assert(purse(world.lead()) + purse(receiver) == has);
        return purse(receiver);
    };
    assert(lend(5000, false) == 0);
    assert(lend(900, true) == 0);
    const auto lent = lend(5000, true);
    assert(lent >= 600 && lent < 2500 && world.actor == &world.lead());
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_sharing: %s\n", error.what());
    return 1;
}
