// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party's leftovers (d2d's own: share_gear, stash_junk): a rare sword the leader has no use for goes from its
// stash to the Barbarian, who puts it on; what helps nobody is brought out and sold; uniques, runes and what's for a
// higher level stay. Neither for a leader a person plays, nor one alone.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <sharing.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <tuple>
#include <utility>
#include <vector>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    namespace panel = d2d::d2s::item_panel;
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
        character.stats.values[d2d::d2s::kLevel] = 35;
        character.stats.values[d2d::d2s::kStr] = character.stats.values[d2d::d2s::kDex] = cls == d2d::d2s::kBarbarian ? 120 : 30;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kSorceress, "Leader"));
    auto& lead = world.lead();
    const auto* camp = data->level(d2d::rules::level_ids::kRogueEncampment);
    assert(camp);
    world.arrive(camp, camp->start.first, camp->start.second, "Rogue Encampment");
    int next_id = 9000;
    const auto stash = [&](const char* code, int quality, int item_level = 30) {
        d2d::d2s::Item item;
        item.id = ++next_id;
        item.code = code;
        item.quality = quality;
        item.identified = true;
        item.ilvl = item_level;
        item.durability = item.max_durability = 40;
        item.location = d2d::d2s::item_location::kStored;
        item.panel = panel::kStash;
        world.act_as(lead);
        const auto [column, row] = d2d::autopilot::room_in(world, panel::kStash, item);
        assert(column >= 0);
        item.column = column;
        item.row = row;
        lead.character.items.push_back(std::move(item));
        return next_id;
    };
    const auto has = [](const World::Player& hero, int item_id) { return std::ranges::contains(hero.character.items, item_id, &d2d::d2s::Item::id); };
    const int sword = stash("bsd", 6), club = stash("clb", 6), rune = stash("r01", 2), unique = stash("clb", 7);

    // Alone, or with a person at the keys: hands off.
    lead.autopiloted = true;
    assert(d2d::autopilot::stash_junk(world) < 0);
    auto& barbarian = world.join(make(d2d::d2s::kBarbarian, "Fighter"));
    barbarian.offline_follower = true;
    lead.autopiloted = false;
    assert(d2d::autopilot::stash_junk(world) < 0 && !d2d::autopilot::share_gear(world) && has(lead, sword));
    lead.autopiloted = true;

    // The sword is the Barbarian's; till then it's no junk.
    assert(d2d::autopilot::stash_junk(world) != sword);
    assert(d2d::autopilot::share_gear(world) && has(barbarian, sword) && has(lead, club));
    assert(d2d::autopilot::stash_junk(world) == club);
    // A socketed shield nobody waits for goes too, and before a club the bags have no room for.
    const int shield = stash("lrg", 2);
    auto& base = *std::ranges::find(lead.character.items, shield, &d2d::d2s::Item::id);
    base.socketed = true;
    base.sockets = 2;
    assert(d2d::autopilot::fate_of(world, base) == d2d::autopilot::ItemFate::sell);
    lead.autopiloted = false;
    assert(d2d::autopilot::fate_of(world, base) == d2d::autopilot::ItemFate::stash);
    lead.autopiloted = true;
    {
        const auto before = lead.character.items;
        d2d::d2s::Item filler;
        filler.code = "mp1";
        filler.quality = 2;
        filler.location = d2d::d2s::item_location::kStored;
        filler.panel = panel::kInventory;
        std::erase_if(lead.character.items, [&](const auto& item) { return item.id == shield; });
        for (auto spot = d2d::autopilot::room_in(world, panel::kInventory, filler); spot.first >= 0; spot = d2d::autopilot::room_in(world, panel::kInventory, filler)) {
            filler.id = ++next_id;
            std::tie(filler.column, filler.row) = spot;
            lead.character.items.push_back(filler);
        }
        assert(d2d::autopilot::stash_junk(world) < 0);
        lead.character.items = before;
    }
    assert(world.actor == &lead && !d2d::autopilot::share_gear(world));

    // Uniques in the bags, of use to her or not, room in the stash or none: an ethereal Titan's Revenge, a Sandstorm
    // Trek and a charm that does little for her are never for sale.
    for (auto* const holder : { &lead, &barbarian })
        for (const bool full : { false, true }) {
            world.act_as(*holder);
            const auto before = holder->character.items;
            d2d::d2s::Item filler;
            filler.code = "gcv";
            filler.location = d2d::d2s::item_location::kStored;
            filler.panel = panel::kStash;
            for (auto spot = d2d::autopilot::room_in(world, panel::kStash, filler); full && spot.first >= 0; spot = d2d::autopilot::room_in(world, panel::kStash, filler)) {
                std::tie(filler.column, filler.row) = spot;
                holder->character.items.push_back(filler);
            }
            for (const char* code : { "ama", "uvb", "cm1" }) {
                d2d::d2s::Item piece;
                piece.code = code;
                piece.quality = 7;
                piece.identified = piece.ethereal = true;
                piece.quantity = piece.durability = piece.max_durability = 20;
                piece.location = d2d::d2s::item_location::kStored;
                piece.panel = panel::kInventory;
                assert(d2d::autopilot::fate_of(world, piece) != d2d::autopilot::ItemFate::sell);
            }
            holder->character.items = before;
        }
    world.act_as(lead);

    // A visit to town: the club's sold, the rest stays.
    const auto purse = lead.character.stats.get(d2d::d2s::kGold);
    d2d::autopilot::Brain runner, helper;
    runner.set_enabled(true);
    std::uint32_t now = 1000;
    for (int tick = 0; tick < 3000 && (has(lead, club) || has(lead, shield)); ++tick) {
        auto decision = runner.tick_party(world);
        std::vector<Order> orders;
        for (auto& command : decision.commands) orders.push_back({ lead.id, std::move(command) });
        helper.assist(world, barbarian, orders);
        world.tick(orders, now + kTickMs, now);
        world.act_as(lead);
        now += kTickMs;
    }
    std::printf("gold %lld -> %lld\n", static_cast<long long>(purse), static_cast<long long>(lead.character.stats.get(d2d::d2s::kGold)));
    assert(!has(lead, club) && !has(lead, shield) && has(lead, rune) && (has(lead, unique) || has(barbarian, unique)));
    const auto worn = std::ranges::find(barbarian.character.items, sword, &d2d::d2s::Item::id);
    assert(worn != barbarian.character.items.end() && worn->location == d2d::d2s::item_location::kEquipped);
    std::puts("OK: gear to whom it helps, the rest out of the stash");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_stash: %s\n", error.what());
    return 1;
}
