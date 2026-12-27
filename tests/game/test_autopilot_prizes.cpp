// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The elite bases the autopilot keeps for runewords: an ethereal polearm or one of four sockets, an Archon Plate, a
// Monarch, a Phase Blade, the best of each kind in the leader's stash, a follower's find too. They were sold.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <runewords.hpp>
#include <sharing.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>

using namespace d2d::game;
using d2d::autopilot::ItemFate;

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
        character.stats.values[d2d::d2s::kLevel] = 75;
        character.stats.values[d2d::d2s::kStr] = character.stats.values[d2d::d2s::kDex] = 200;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kSorceress, "Leader"));
    auto& lead = world.lead();
    lead.autopiloted = true;
    auto& follower = world.join(make(d2d::d2s::kBarbarian, "Fighter"));
    follower.offline_follower = true;
    const auto* camp = data->level(d2d::rules::level_ids::kRogueEncampment);
    assert(camp);
    world.act_as(lead);
    world.arrive(camp, camp->start.first, camp->start.second, "Rogue Encampment");
    int next_id = 9000;
    const auto base = [&](const char* code, int sockets, bool ethereal = false) {
        d2d::d2s::Item item;
        item.id = ++next_id;
        item.code = code;
        item.quality = 2;
        item.identified = true;
        item.ilvl = 80;
        item.sockets = sockets;
        item.socketed = sockets > 0;
        item.ethereal = ethereal;
        item.durability = item.max_durability = 40;
        const auto& row = data->rules.item_base.at(code);
        item.defense = row.maxac * (ethereal ? 3 : 2) / 2;
        item.location = d2d::d2s::item_location::kStored;
        item.panel = panel::kInventory;
        return item;
    };
    const auto prize = [&](const char* code, int sockets, bool ethereal = false) { return d2d::autopilot::prize_base(world, base(code, sockets, ethereal)); };
    // Giant Thresher, Archon Plate, Dusk Shroud, Monarch, Sacred Targe, Phase Blade, Berserker Axe.
    assert(prize("7s8", 4) && prize("7s8", 4, true) && prize("7s8", 0, true) && prize("utp", 0) && prize("utp", 4) && prize("uui", 3));
    assert(prize("uit", 4) && prize("pab", 4) && prize("7cr", 5) && prize("7wa", 6));
    // No holes for one, the wrong number, one too heavy, a lesser one, and what's been made something of.
    assert(!prize("7s8", 0) && !prize("7s8", 2, true) && !prize("utp", 1) && !prize("uar", 4) && !prize("9s8", 4) && !prize("plt", 4) && !prize("uit", 2));
    auto magic = base("utp", 0);
    magic.quality = 4;
    auto made = base("utp", 4);
    made.runeword = true;
    assert(!d2d::autopilot::prize_base(world, magic) && !d2d::autopilot::prize_base(world, made));
    std::puts("OK: the bases");

    // The best of a kind stays, in the stash; a lesser one is sold, nor picked up again.
    const auto carry = [&](World::Player& hero, d2d::d2s::Item item, int where) {
        world.act_as(hero);
        const auto [column, row] = d2d::autopilot::room_in(world, where, item);
        assert(column >= 0);
        item.panel = where;
        item.column = column;
        item.row = row;
        hero.character.items.push_back(item);
        world.act_as(lead);
        return item.id;
    };
    const auto fate = [&](int item_id) { return d2d::autopilot::fate_of(world, *std::ranges::find(lead.character.items, item_id, &d2d::d2s::Item::id)); };
    const int plain = carry(lead, base("7s8", 4), panel::kStash);
    assert(fate(plain) == ItemFate::stash && !prize("7s8", 4) && prize("7s8", 4, true) && d2d::autopilot::worth_picking(world, base("7s8", 4, true)));
    const int ethereal = carry(lead, base("7s8", 4, true), panel::kInventory);
    assert(fate(ethereal) == ItemFate::stash && !d2d::autopilot::prize_base(world, *std::ranges::find(lead.character.items, plain, &d2d::d2s::Item::id)));
    const int plate = carry(lead, base("utp", 0), panel::kInventory);
    assert(fate(plate) == ItemFate::stash && !d2d::autopilot::improves(world, *std::ranges::find(lead.character.items, plate, &d2d::d2s::Item::id)));
    std::puts("OK: one of each is kept");

    // A follower's goes to the leader, not to a smith.
    const int blade = carry(follower, base("7cr", 5), panel::kInventory);
    world.act_as(follower);
    assert(d2d::autopilot::fate_of(world, *std::ranges::find(follower.character.items, blade, &d2d::d2s::Item::id)) == ItemFate::keep);
    world.act_as(lead);
    assert(d2d::autopilot::share_gear(world) && std::ranges::contains(lead.character.items, blade, &d2d::d2s::Item::id) && fate(blade) == ItemFate::stash);
    std::puts("OK: a follower's goes to the leader");

    // Nothing of the kind while a person plays.
    lead.autopiloted = false;
    assert(!prize("uit", 4));
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_prizes: %s\n", error.what());
    return 1;
}
