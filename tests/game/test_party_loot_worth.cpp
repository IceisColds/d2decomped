// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// What the autopilot's heroes make of loot (d2d's own: worth_picking, fate_of): from level 30, short of gold, whatever
// sells well is picked up and gems and low runes are sold; penniless, what sells is picked up at any level; with gold enough neither. A rare no better than what's
// worn is sold either way; uniques, sets and high runes never.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <tuple>
#include <utility>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    using d2d::autopilot::fate_of;
    using d2d::autopilot::ItemFate;
    using d2d::autopilot::worth_picking;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kSorceress, "Leader", false, true, rng);
    Character character;
    character.name = "Leader";
    character.character_class = d2d::d2s::kSorceress;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = true;
    character.expansion = true;
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    world.lead().autopiloted = true;
    auto& stats = world.lead().character.stats.values;
    const auto hero = [&](int level, int gold) {
        stats[d2d::d2s::kLevel] = level;
        stats[d2d::d2s::kGold] = gold;
        stats[d2d::d2s::kGoldBank] = 0;
    };
    const auto thing = [](const char* code, int quality) {
        d2d::d2s::Item item;
        item.id = 9001;
        item.code = code;
        item.quality = quality;
        item.identified = true;
        item.ilvl = 40;
        item.location = d2d::d2s::item_location::kStored;
        item.panel = d2d::d2s::item_panel::kInventory;
        return item;
    };
    const auto perfect = thing("gpr", 2), chipped = thing("gcr", 2), low_rune = thing("r06", 2), high_rune = thing("r20", 2);
    auto plate = thing("plt", 2);                     // full plate, plain: too heavy for her, dear to a vendor
    plate.defense = 160;
    plate.durability = plate.max_durability = 70;
    const auto quiver = thing("aqv", 2);
    const auto spear = thing("pik", 6);               // a rare too heavy for her
    const auto unique = thing("pik", 7), set = thing("pik", 5);

    hero(40, 500);                                    // short of gold
    std::printf("poor: plate %d, quiver %d, chipped %d; gem fate %d, low rune %d, high rune %d, rare %d\n", int(worth_picking(world, plate)), int(worth_picking(world, quiver)),
                int(worth_picking(world, chipped)), int(fate_of(world, perfect)), int(fate_of(world, low_rune)), int(fate_of(world, high_rune)), int(fate_of(world, spear)));
    assert(worth_picking(world, plate) && !worth_picking(world, chipped) && !worth_picking(world, quiver));
    assert(fate_of(world, perfect) == ItemFate::sell && fate_of(world, low_rune) == ItemFate::sell);
    assert(fate_of(world, thing("r07", 2)) != ItemFate::sell && fate_of(world, thing("r05", 2)) != ItemFate::sell);     // her Stealth's
    assert(fate_of(world, high_rune) == ItemFate::stash);
    assert(fate_of(world, unique) == ItemFate::stash && fate_of(world, set) == ItemFate::stash);
    assert(fate_of(world, spear) == ItemFate::sell);

    hero(40, 50000);                                  // enough: no junk for the gold of it
    assert(!worth_picking(world, plate) && !worth_picking(world, chipped) && !worth_picking(world, quiver));
    assert(fate_of(world, perfect) == ItemFate::stash && fate_of(world, low_rune) == ItemFate::stash);
    assert(fate_of(world, spear) == ItemFate::sell && fate_of(world, unique) == ItemFate::stash);

    hero(70, 50000);                                  // not enough for Hell
    assert(worth_picking(world, plate) && !worth_picking(world, chipped) && fate_of(world, perfect) == ItemFate::sell);
    assert(fate_of(world, high_rune) == ItemFate::stash && fate_of(world, unique) == ItemFate::stash);
    hero(70, 200000);
    assert(!worth_picking(world, plate) && fate_of(world, perfect) == ItemFate::stash);

    hero(20, 5000);                                   // below level 30 only who's penniless, and gems are kept
    assert(!worth_picking(world, plate) && fate_of(world, perfect) == ItemFate::stash);
    hero(20, 500);
    assert(worth_picking(world, plate) && !worth_picking(world, chipped) && fate_of(world, perfect) == ItemFate::stash);
    std::puts("OK: loot valued by what it sells for");

    // Alone she pays for every potion herself: from level 24, and with more gold than a party counts as enough.
    hero(26, 25000);
    assert(worth_picking(world, plate) && !worth_picking(world, chipped) && !worth_picking(world, quiver));
    hero(40, 40000);
    assert(worth_picking(world, plate));
    auto& other = world.join(world.lead().character);
    other.offline_follower = true;
    world.act_as(world.lead());
    assert(!worth_picking(world, plate));
    world.players.pop_back();
    world.act_as(world.lead());
    assert(worth_picking(world, plate));
    std::puts("OK: alone more is worth its price");

    // With no room in the stash a spare low rune or a gem is sold; one her runewords want, a high one or a unique stays.
    auto& owned = world.lead().character.items;
    const auto before = owned;
    const auto spare = thing("r06", 2), wanted = thing("r07", 2);
    hero(60, 300000);
    auto staff = thing("6ws", 2);
    staff.socketed = true;
    staff.sockets = 2;
    assert(fate_of(world, staff) == ItemFate::stash);
    assert(fate_of(world, spare) == ItemFate::stash && fate_of(world, perfect) == ItemFate::stash);
    int filler = 9100;
    for (auto [column, row] = d2d::autopilot::room_in(world, d2d::d2s::item_panel::kStash, spare); column >= 0;
         std::tie(column, row) = d2d::autopilot::room_in(world, d2d::d2s::item_panel::kStash, spare)) {
        auto gem = thing("gpr", 2);
        gem.id = ++filler;
        gem.panel = d2d::d2s::item_panel::kStash;
        gem.column = column;
        gem.row = row;
        owned.push_back(std::move(gem));
    }
    assert(fate_of(world, spare) == ItemFate::sell && fate_of(world, perfect) == ItemFate::sell);
    assert(fate_of(world, wanted) == ItemFate::stash && fate_of(world, high_rune) == ItemFate::stash && fate_of(world, unique) == ItemFate::stash);
    assert(fate_of(world, owned.back()) == ItemFate::stash);           // what's in there stays
    // Sold too: a socketed staff she's too young for, which is only for the stash; and, short of gold, a rune up to Um.
    assert(fate_of(world, staff) == ItemFate::sell);
    hero(60, 20000);
    assert(fate_of(world, high_rune) == ItemFate::sell && fate_of(world, thing("r21", 2)) == ItemFate::stash && fate_of(world, wanted) == ItemFate::stash);
    hero(60, 300000);
    owned = before;
    std::puts("OK: a full stash sells what's spare");

    // A potion or a loose scroll the bags have room for, not one they haven't: she stood over it for ever.
    const auto potion = thing("mp5", 2), healing = thing("hp5", 2), scroll = thing("tsc", 2);
    world.lead().character.items.clear();
    assert(worth_picking(world, potion) && worth_picking(world, healing) && worth_picking(world, scroll));
    const auto& bag = data->inv_layout[d2d::d2s::kSorceress];
    for (int cell = 0; cell < bag.cols * bag.rows; ++cell) {
        auto gem = chipped;
        gem.id = 9100 + cell;
        gem.column = cell % bag.cols;
        gem.row = cell / bag.cols;
        world.lead().character.items.push_back(std::move(gem));
    }
    // Without a belt four still go at the waist.
    assert(worth_picking(world, potion) && !worth_picking(world, scroll));
    for (int box = 0; box < 4; ++box) {
        auto drink = healing;
        drink.id = 9200 + box;
        drink.location = d2d::d2s::item_location::kBelt;
        drink.column = box;
        world.lead().character.items.push_back(std::move(drink));
    }
    assert(!worth_picking(world, potion) && !worth_picking(world, healing) && !worth_picking(world, scroll));
    std::puts("OK: no potion there's no room for");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_loot_worth: %s\n", error.what());
    return 1;
}
