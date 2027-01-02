// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party's Cube (d2d's own: use_cube): three spare runes become the one a runeword lacks, never one that's
// wanted itself; loot nobody wears becomes a crafted piece or an amulet, given to whom it improves; nothing's made with
// something in the Cube, for a person's leader or while the gold's for potions. A guard gets a polearm, once.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <crafting.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <runewords.hpp>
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
    namespace place = d2d::d2s::item_location;
    namespace panel = d2d::d2s::item_panel;
    using d2d::autopilot::use_cube;
    using d2d::d2s::Item;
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
        character.stats.values[d2d::d2s::kLevel] = 35;
        character.stats.values[d2d::d2s::kStr] = 80;
        character.stats.values[d2d::d2s::kDex] = 60;
        character.stats.values[d2d::d2s::kGold] = 20000;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kSorceress, "Leader"));
    auto& barbarian = world.join(make(d2d::d2s::kBarbarian, "Fighter"));
    barbarian.offline_follower = true;
    auto& lead = world.lead();
    lead.autopiloted = true;
    const auto* camp = data->level(d2d::rules::level_ids::kRogueEncampment);
    assert(camp);
    world.arrive(camp, camp->start.first, camp->start.second, "Rogue Encampment");
    world.act_as(lead);
    int next_id = 9000;
    const auto give = [&](World::Player& hero, const char* code, int quality = 2, int grid = panel::kInventory) {
        Item item;
        item.id = ++next_id;
        item.code = code;
        item.quality = quality;
        item.identified = true;
        item.ilvl = 40;
        if (const auto base = data->rules.item_base.find(code); base != data->rules.item_base.end() && base->second.durability > 0) item.durability = item.max_durability = 20;
        item.location = place::kStored;
        item.panel = grid;
        world.act_as(hero);
        const auto [column, row] = d2d::autopilot::room_in(world, grid, item);
        assert(column >= 0);
        item.column = column;
        item.row = row;
        hero.character.items.push_back(std::move(item));
        world.act_as(lead);
        return next_id;
    };
    const auto find = [](World::Player& hero, int item_id) -> Item* {
        const auto found = std::ranges::find(hero.character.items, item_id, &Item::id);
        return found == hero.character.items.end() ? nullptr : &*found;
    };
    const auto count = [&](const char* code) {
        std::ptrdiff_t held = 0;
        for (const auto* hero : { &lead, &barbarian }) held += std::ranges::count(hero->character.items, code, &Item::code);
        return held;
    };
    const auto cube_empty = [&] {
        return !lead.held && std::ranges::none_of(lead.character.items, [](const Item& item) { return item.location == place::kStored && item.panel == panel::kCube; });
    };
    std::uint32_t now = 1000;
    // One go at the Cube: whether anything was made.
    const auto turn = [&] {
        const auto wanted = use_cube(world);
        std::vector<Order> given;
        for (const auto& order : wanted) given.push_back({ lead.id, order });
        world.tick(given, now + kTickMs, now);
        now += kTickMs;
        world.act_as(lead);
        assert(wanted.empty() || cube_empty());
        return !wanted.empty();
    };

    // Two Stealths to make: the Barbarian's Nefs and the stash's become an Eth each, and none is made of what's wanted.
    give(barbarian, "r04");
    give(barbarian, "r04");
    give(lead, "r04", 2, panel::kStash);
    const int short_eth = d2d::autopilot::rune_spare(world, "r05");
    assert(short_eth <= -2 && d2d::autopilot::rune_spare(world, "r04") == 3);
    assert(!turn());                                                      // no Cube yet
    const int box = give(lead, "box");
    lead.autopiloted = false;
    assert(!turn());
    lead.autopiloted = true;
    const int part = give(lead, "vip", 2, panel::kCube);
    assert(!turn() && count("r04") == 3);
    std::erase_if(lead.character.items, [&](const Item& item) { return item.id == part; });
    // By way of the leader's own chores in town.
    for (int tick = 0; tick < 10 && count("r05") == 0; ++tick) {
        d2d::autopilot::Decision chores;
        static_cast<void>(d2d::autopilot::tidy_bags(d2d::autopilot::snapshot_from(world), chores));
        std::vector<Order> given;
        for (const auto& order : chores.commands) given.push_back({ lead.id, order });
        world.tick(given, now + kTickMs, now);
        now += kTickMs;
        world.act_as(lead);
    }
    assert(cube_empty());
    assert(count("r04") == 0 && count("r05") == 1 && d2d::autopilot::rune_spare(world, "r05") == short_eth + 1 && !turn());
    for (int rune = 0; rune < 2; ++rune) give(barbarian, "r04");
    assert(!turn() && count("r04") == 2);                                 // too few
    give(barbarian, "r05");
    for (int rune = 0; rune < 2; ++rune) give(barbarian, "r06");
    give(lead, "r06");
    assert(turn() && count("r06") == 0 && count("r07") == 1 && count("r05") == 2 && count("r04") == 2);
    for (int rune = 0; rune < 2; ++rune) give(lead, "r07");
    assert(d2d::autopilot::rune_spare(world, "r07") <= 0 && !turn() && count("r07") == 3);
    std::puts("runes climb");

    // The Barbarian's hands are better served by a craft than by what he wears; the base is no use as it is.
    for (auto* hero : { &lead, &barbarian }) {
        auto& items = hero->character.items;
        std::erase_if(items, [&](const Item& item) { return item.id != box && item.location != place::kEquipped; });
        const int gloves = give(*hero, "lgl", 4);
        auto& worn = *find(*hero, gloves);
        worn.location = place::kEquipped;
        worn.slot = d2d::d2s::body_location::kGloves;
        worn.props.push_back({ .stat = d2d::d2s::kMaxLife, .value = 6 });
    }
    const int base = give(barbarian, "vgl", 4);
    give(lead, "jew", 4);
    give(lead, "r04", 2, panel::kStash);
    give(barbarian, "gpr");
    assert(!turn() && count("gpr") == 1);                                 // no potions: gold goes there first
    for (int potion = 0; potion < 8; ++potion) give(lead, "mp5");
    for (auto* hero : { &lead, &barbarian })
        for (int potion = 0; potion < 4; ++potion) give(*hero, "hp4");
    for (auto* hero : { &lead, &barbarian }) hero->character.stats.values[d2d::d2s::kGold] = 1000;
    assert(!turn() && count("gpr") == 1);
    for (auto* hero : { &lead, &barbarian }) hero->character.stats.values[d2d::d2s::kGold] = 20000;
    assert(turn() && !find(barbarian, base) && count("gpr") == 0 && count("jew") == 0 && count("r04") == 0);
    const auto crafted = [](World::Player& hero) { return std::ranges::count(hero.character.items, 8, &Item::quality); };
    assert(crafted(lead) == 1);
    assert(!turn() && crafted(lead) == 0 && crafted(barbarian) == 1);     // his

    // Three rings no one wears: an amulet for bare necks.
    for (auto* hero : { &lead, &barbarian })
        for (int worn = d2d::d2s::body_location::kRightRing; worn <= d2d::d2s::body_location::kLeftRing; ++worn) {
            auto& ring = *find(*hero, give(*hero, "rin", 4));
            ring.location = place::kEquipped;
            ring.slot = worn;
            ring.props.push_back({ .stat = d2d::d2s::kMaxLife, .value = 10 });
        }
    for (int ring = 0; ring < 3; ++ring) give(ring ? barbarian : lead, "rin", 4);
    const auto rings = count("rin");
    assert(turn() && count("rin") == rings - 3 && count("amu") == 1);
    assert(find(lead, box));

    // A polearm for Act 2's guard: its parts kept, one of each, till they're all there; then into its hand, and no second.
    using d2d::autopilot::fate_of;
    using d2d::autopilot::ItemFate;
    for (auto* hero : { &lead, &barbarian }) {                                          // no use for a kris themselves
        std::erase_if(hero->character.items, [&](const Item& item) { return item.location == place::kEquipped && (item.slot == d2d::d2s::body_location::kRightArm || item.slot == d2d::d2s::body_location::kLeftArm); });
        auto& axe = *find(*hero, give(*hero, "gax"));
        axe.location = place::kEquipped;
        axe.slot = d2d::d2s::body_location::kRightArm;
    }
    const int kris = give(barbarian, "kri");
    world.act_as(barbarian);
    assert(!d2d::autopilot::polearm_part(world, *find(barbarian, kris)));                 // nobody to hold it
    world.act_as(lead);
    int hire_id = -1;
    for (const auto& row : data->rules.hirelings)
        if (hire_id < 0 && row.version >= 100 && row.difficulty == 1 && d2d::autopilot::guard_with(world, row.id, 35, {})) hire_id = row.id;
    assert(hire_id >= 0);
    lead.character.header.merc_seed = 77;
    lead.character.header.merc_type = std::uint16_t(hire_id);
    lead.character.header.merc_exp = 100 * 36 * 35 * 35;
    world.spawn_merc();
    assert(lead.merc);
    world.act_as(barbarian);
    assert(fate_of(world, *find(barbarian, kris)) == ItemFate::keep);
    const int second = give(barbarian, "kri");
    world.act_as(barbarian);
    assert(fate_of(world, *find(barbarian, second)) == ItemFate::sell);
    std::erase_if(barbarian.character.items, [&](const Item& item) { return item.id == second; });
    world.act_as(lead);
    give(lead, "sst");
    const int belt = give(lead, "lbl");
    for (auto* hero : { &lead, &barbarian }) {                                          // better ones on already
        std::erase_if(hero->character.items, [&](const Item& item) { return item.location == place::kEquipped && item.slot == d2d::d2s::body_location::kBelt; });
        auto& belted = *find(*hero, give(*hero, "tbl", 4));
        belted.location = place::kEquipped;
        belted.slot = d2d::d2s::body_location::kBelt;
    }
    assert(fate_of(world, *find(lead, belt)) == ItemFate::keep && !turn());                // no diamond
    Item chip{ .code = "gcw", .identified = true, .ilvl = 10 };
    assert(d2d::autopilot::worth_picking(world, chip));
    give(barbarian, "gcw");
    assert(turn() && count("kri") == 0 && count("sst") == 0 && count("gcw") == 0 && !find(lead, belt));
    assert(!turn());                                                      // its unit id comes with the next tick
    const auto weapon = std::ranges::find_if(lead.character.items, [&](const Item& item) { return d2d::autopilot::cube_polearm(world, item); });
    assert(weapon != lead.character.items.end());
    const int polearm = weapon->id;
    std::printf("a %s for a guard of level %d with strength %d\n", weapon->code.c_str(), lead.merc_st.level, lead.merc_st.str);
    assert(d2d::autopilot::mercenary_takes(world, lead, *weapon));
    assert(turn() && !lead.held && std::ranges::contains(lead.character.merc_items, polearm, &Item::id));
    assert(d2d::autopilot::outfitted_here(world, lead) && !d2d::autopilot::worth_picking(world, chip) && !turn());

    // A follower's guard gets one too, through the follower, and keeps it over a plain weapon that hits harder.
    barbarian.character.header.merc_seed = 78;
    barbarian.character.header.merc_type = std::uint16_t(hire_id);
    barbarian.character.header.merc_exp = lead.character.header.merc_exp;
    world.act_as(barbarian);
    world.spawn_merc();
    world.act_as(lead);
    assert(barbarian.merc);
    const auto made = [&](World::Player& hero) { return std::ranges::count_if(hero.character.items, [&](const Item& item) { return d2d::autopilot::cube_polearm(world, item); }); };
    for (int attempt = 0; attempt < 10 && made(barbarian) == 0; ++attempt) {              // some need more strength than it has
        std::erase_if(lead.character.items, [&](const Item& item) { return d2d::autopilot::cube_polearm(world, item); });
        for (const char* code : { "kri", "sst", "lbl", "gcw" }) give(lead, code);
        assert(turn() && !turn());                                        // its unit id comes with the next tick
        assert(!turn());
    }
    assert(made(lead) == 0 && made(barbarian) == 1);
    const auto arm = [&] {
        world.act_as(barbarian);
        std::vector<Order> given;
        for (const auto& order : d2d::autopilot::arm_mercenary(world)) given.push_back({ barbarian.id, order });
        world.act_as(lead);
        world.tick(given, now + kTickMs, now);
        now += kTickMs;
        world.act_as(lead);
        return !given.empty();
    };
    const auto guard_has = [&] { return std::ranges::any_of(barbarian.character.merc_items, [&](const Item& item) { return d2d::autopilot::cube_polearm(world, item); }); };
    assert(arm() && made(barbarian) == 0 && guard_has());
    give(barbarian, "vou");
    assert(!arm() && guard_has() && !turn());
    std::puts("OK: runes climb to the ones wanted, loot becomes gear for whom it helps");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_crafting: %s\n", error.what());
    return 1;
}
