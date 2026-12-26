// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party takes Antidotes to Andariel (ward_purchase, drink_ward:
// d2d's own). Once the way to her is open the leader and a follower buy them
// from Akara, not before; one is drunk by her side, no second while it works. So with Thawing Potions for Baal.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <monster_ids.hpp>
#include <quests.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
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
        character.stats.values[d2d::d2s::kGold] = 3000;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    const auto antidotes = [](const World::Player& hero) { return int(std::ranges::count(hero.character.items, "yps", &d2d::d2s::Item::code)); };
    for (const bool open : { false, true }) {
        set_map_seed(*data, seed, 0);
        World trip(&*data, -1, -1);
        trip.enter(make(1, "Runner"));
        trip.join(make(3, "Guard")).offline_follower = true;
        auto& guard = *trip.players.back();
        std::erase_if(guard.character.items, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_healing(item.code) || d2d::autopilot::is_mana(item.code); });
        trip.act_as(trip.lead());
        if (open) trip.set_waypoint(waypoint_index(*data, d2d::rules::level_ids::kJailLevel1));
        // That alone is worth a stop at Akara, and no other vendor.
        assert(d2d::autopilot::party_lacks_ward(trip, d2d::rules::monster_ids::kAkara) == open);
        assert(!d2d::autopilot::party_lacks_ward(trip, d2d::rules::monster_ids::kCharsi));
        d2d::autopilot::Brain runner, helper;
        runner.set_enabled(true);
        std::uint32_t now = 60 * kTickMs;
        for (int tick = 0; tick < 3000 && in_town(trip.level); ++tick, now += kTickMs) {
            auto decision = runner.tick(d2d::autopilot::snapshot_from(trip));
            std::vector<Order> orders;
            for (auto& command : decision.commands) orders.push_back({ trip.lead().id, std::move(command) });
            helper.assist(trip, guard, orders);
            trip.tick(orders, now + kTickMs, now);
        }
        std::printf("way open %d: leader %d, follower %d antidotes\n", int(open), antidotes(trip.lead()), antidotes(guard));
        assert(open ? antidotes(trip.lead()) == 2 && antidotes(guard) == 2 : antidotes(trip.lead()) + antidotes(guard) == 0);
        if (!open) continue;
        assert(!d2d::autopilot::party_lacks_ward(trip, d2d::rules::monster_ids::kAkara));

        // By Andariel: one down, and no second while it lasts.
        const auto* lair = data->level(d2d::rules::level_ids::kCatacombsLevel4);
        assert(lair);
        auto& lead = trip.lead();
        trip.act_as(lead);
        const auto [spot_x, spot_y] = lair->nearest_free(float(lair->ds1.width()) / 2, float(lair->ds1.height()) / 2);
        trip.arrive(lair, spot_x, spot_y, "the test");
        trip.fight.monsters.clear();
        const auto drinks = [&] {
            trip.act_as(lead);
            const auto snap = d2d::autopilot::snapshot_from(trip);
            d2d::autopilot::Decision decision;
            d2d::autopilot::drink_ward(snap, decision);
            return std::move(decision.commands);
        };
        assert(drinks().empty());                                      // she isn't near
        trip.fight.monsters.push_back(make_monster(*data, d2d::rules::monster_ids::kAndariel, lead.player.x + 3, lead.player.y, rng, 0));
        auto commands = drinks();
        assert(commands.size() == 1);
        std::vector<Order> orders;
        orders.push_back({ lead.id, std::move(commands.front()) });
        trip.tick(orders, now + kTickMs, now);
        trip.act_as(lead);
        assert(antidotes(lead) == 1 && std::ranges::any_of(lead.potion_states, [](const auto& state) { return state.state == "antidote"; }));
        assert(drinks().empty());
        // Her quest done, the one left goes too: its cell is wanted.
        auto& quests = lead.character.header.quests[0];
        d2d::rules::quest::set(quests, d2d::rules::AndyQuest::kQuest, 0);
        assert(drinks().size() == 1);
    }

    // Baal's Thawing Potion comes from Malah once the way to him is open, and Duriel dead long since doesn't use it up.
    {
        set_map_seed(*data, seed, 0);
        World trip(&*data, -1, -1);
        trip.enter(make(0, "Spear"));
        auto& lead = trip.lead();
        trip.act_as(lead);
        d2d::rules::quest::set(lead.character.header.quests[0], d2d::rules::SevenTombsQuest::kQuest, 0);
        assert(!d2d::autopilot::party_lacks_ward(trip, d2d::rules::monster_ids::kMalah));
        trip.set_waypoint(waypoint_index(*data, d2d::rules::level_ids::kWorldstoneKeepLevel2));
        assert(d2d::autopilot::party_lacks_ward(trip, d2d::rules::monster_ids::kMalah));
        auto potion = std::ranges::find_if(lead.character.items, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_healing(item.code); });
        assert(potion != lead.character.items.end());
        potion->code = "wms";
        const auto drinks = [&] {
            d2d::autopilot::Decision decision;
            d2d::autopilot::drink_ward(d2d::autopilot::snapshot_from(trip), decision);
            return decision.commands.size();
        };
        const auto* keep = data->level(d2d::rules::level_ids::kWorldstoneKeepLevel2);
        const auto* chamber = data->level(d2d::rules::level_ids::kWorldstoneChamber);
        assert(keep && chamber);
        trip.arrive(keep, keep->start.first, keep->start.second, "the test");
        assert(drinks() == 0);
        trip.arrive(chamber, chamber->start.first, chamber->start.second, "the test");
        trip.fight.monsters.clear();
        assert(drinks() == 0);
        trip.fight.monsters.push_back(make_monster(*data, d2d::rules::EveQuest::kBaal, lead.player.x + 3, lead.player.y, rng, 0));
        assert(drinks() == 1);
    }
    std::puts("OK: Antidotes bought for Andariel and drunk by her, Thawing Potions for Baal");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_wards: %s\n", error.what());
    return 1;
}
