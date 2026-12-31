// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A hero alone and poor climbs out of it (d2d's own): with no weapon left an Amazon takes up any blade and spends
// what she has on one, a penniless hero picks up what sells at any level, a Druid arms himself as a fighter till Fissure
// comes at 12, and whoever has a few potions buys a Town Portal before more: without one they walked home each time.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <crafting.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <item_price.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <monster_ids.hpp>
#include <runewords.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    namespace place = d2d::d2s::item_location;
    using d2d::autopilot::casts_spells;
    using d2d::autopilot::improves;
    using d2d::autopilot::unarmed;
    using d2d::autopilot::worth_picking;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    set_map_seed(*data, seed, 0);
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
    const auto purse = [](World& world, int level, int gold) {
        auto& stats = world.lead().character.stats.values;
        stats[d2d::d2s::kLevel] = level;
        stats[d2d::d2s::kGold] = gold;
        stats[d2d::d2s::kGoldBank] = 0;
    };
    const auto thing = [](const char* code) {
        d2d::d2s::Item item;
        item.id = 9001;
        item.code = code;
        item.quality = 2;
        item.identified = true;
        item.ilvl = 10;
        item.durability = item.max_durability = 24;
        item.location = place::kStored;
        item.panel = d2d::d2s::item_panel::kInventory;
        return item;
    };
    {
        World world(&*data, -1, -1);
        world.enter(make(d2d::d2s::kAmazon, "Bare"));
        world.lead().autopiloted = true;
        purse(world, 10, 300);
        const auto blade = thing("ssd");
        auto plate = thing("rng");                     // ring mail: a hundred and more to a vendor
        plate.defense = 45;
        assert(!unarmed(world) && !improves(world, blade));                       // her javelins suit her better
        assert(worth_picking(world, plate));
        purse(world, 10, 5000);
        assert(!worth_picking(world, plate));
        auto& items = world.lead().character.items;
        std::erase_if(items, [](const d2d::d2s::Item& item) { return item.location == place::kEquipped && item.slot == d2d::d2s::body_location::kRightArm; });
        assert(unarmed(world) && improves(world, blade) && worth_picking(world, blade));
        const auto& worn = items.emplace_back(blade);
        items.back().location = place::kEquipped;
        items.back().slot = d2d::d2s::body_location::kRightArm;
        items.back().id = 9002;
        const auto javelins = thing("jav");
        assert(d2d::autopilot::gear_score(world, javelins) > d2d::autopilot::gear_score(world, worn) + 1.f && !unarmed(world));      // only till then
        items.pop_back();
        std::puts("OK: a penniless hero picks up what sells, an empty-handed Amazon any blade");

        purse(world, 10, 300);
        d2d::autopilot::Brain runner;
        runner.set_enabled(true);
        std::uint32_t now = 60 * kTickMs;
        int ticks = 0;
        for (; ticks < 3000 && in_town(world.level) && unarmed(world); ++ticks) {
            std::vector<Order> orders;
            auto decision = runner.tick_party(world);
            for (auto& command : decision.commands) orders.push_back({ world.lead().id, std::move(command) });
            world.tick(orders, now + kTickMs, now);
            now += kTickMs;
        }
        std::printf("armed after %d ticks, %d gold left\n", ticks, int(world.lead().character.stats.get(d2d::d2s::kGold)));
        assert(!unarmed(world));
        std::puts("OK: she buys a weapon before she leaves town");
    }
    {
        // Alone a caster of fire keeps to it till 30; in a party she goes over at 24.
        for (const int cls : { d2d::d2s::kSorceress, d2d::d2s::kAssassin }) {
            World world(&*data, -1, -1);
            world.enter(make(cls, "Fiery"));
            const auto turns = [&] { return d2d::autopilot::endgame_level(d2d::autopilot::snapshot_from(world)); };
            assert(turns() == 30);
            world.join(make(cls, "Other")).offline_follower = true;
            world.act_as(world.lead());
            assert(turns() == d2d::autopilot::kEndgameLevel);
        }
        std::puts("OK: alone, fire till 30");
    }
    {
        // Alone with 10,000 gold: healing potions stronger than the weakest. With 1,000 the weakest do. With a million,
        // none that heals more than he has.
        const auto strong_ones = [&](int gold) {
            World world(&*data, -1, -1);
            world.enter(make(d2d::d2s::kBarbarian, "Thirsty"));
            world.lead().autopiloted = true;
            purse(world, 24, gold);
            auto& stats = world.lead().character.stats.values;
            stats[d2d::d2s::kLife] = stats[d2d::d2s::kMaxLife] = 270 << 8;
            const auto* desert = data->level(d2d::rules::level_ids::kLutGholein);
            assert(desert);
            world.arrive(desert, desert->start.first, desert->start.second, "Lut Gholein");
            d2d::autopilot::Brain runner;
            runner.set_enabled(true);
            std::uint32_t now = 60 * kTickMs;
            const auto carried = [&](bool strong) {
                return std::ranges::count_if(world.lead().character.items, [&](const d2d::d2s::Item& item) { return item.code.starts_with("hp") && (item.code != "hp1") == strong; });
            };
            for (int tick = 0; tick < 6000 && in_town(world.level) && carried(true) + carried(false) < 8; ++tick, now += kTickMs) {
                std::vector<Order> orders;
                auto decision = runner.tick_party(world);
                for (auto& command : decision.commands) orders.push_back({ world.lead().id, std::move(command) });
                world.tick(orders, now + kTickMs, now);
            }
            std::printf("%d gold alone: %d strong healing potions, %d weak\n", gold, int(carried(true)), int(carried(false)));
            std::fflush(stdout);
            assert(carried(true) + carried(false) >= 8);
            const auto most = d2d::autopilot::snapshot_from(world).max_life;
            assert(std::ranges::none_of(world.lead().character.items, [&](const d2d::d2s::Item& item) {
                return item.code.starts_with("hp") && data->rules.potions.at(item.code).life > most; }));
            return carried(true);
        };
        const auto rich = strong_ones(10000), poor = strong_ones(1000), richest = strong_ones(1000000);
        assert(rich > 0 && poor == 0 && richest > 0);
        std::puts("OK: alone, stronger potions as soon as the purse runs to them");
    }
    {
        // Broken in the hand and 137 gold: three healing potions first left her 34, trip after trip, for half an hour.
        World world(&*data, -1, -1);
        world.enter(make(d2d::d2s::kAmazon, "Broken"));
        world.lead().autopiloted = true;
        purse(world, 10, 137);
        for (auto& item : world.lead().character.items)
            if (item.location == place::kEquipped && item.slot == d2d::d2s::body_location::kRightArm) { item.ethereal = true; item.durability = 0; }
        std::erase_if(world.lead().character.items, [](const d2d::d2s::Item& item) { return item.location != place::kEquipped; });
        assert(unarmed(world));
        d2d::autopilot::Brain runner;
        runner.set_enabled(true);
        std::uint32_t now = 60 * kTickMs;
        for (int tick = 0; tick < 4000 && in_town(world.level) && unarmed(world); ++tick, now += kTickMs) {
            std::vector<Order> orders;
            auto decision = runner.tick_party(world);
            for (auto& command : decision.commands) orders.push_back({ world.lead().id, std::move(command) });
            world.tick(orders, now + kTickMs, now);
        }
        std::printf("broken weapon, 137 gold: armed %d, %d gold left\n", int(!unarmed(world)), int(world.lead().character.stats.get(d2d::d2s::kGold)));
        std::fflush(stdout);
        assert(!unarmed(world));
        std::puts("OK: the last gold goes on a weapon before potions");
    }
    {
        // A weapon nearly broken, better than any in the shops, broken armour, and gold for the weapon alone: the smith mends that. All of it was too dear, so he
        // mended nothing, trip after trip.
        World world(&*data, -1, -1);
        world.enter(make(d2d::d2s::kBarbarian, "Battered"));
        world.lead().autopiloted = true;
        auto& items = world.lead().character.items;
        items.clear();
        const auto battered = [&](const char* code, int slot, int most) -> d2d::d2s::Item& {
            auto& worn = items.emplace_back(thing(code));
            worn.id = 9200 + slot;
            worn.location = place::kEquipped;
            worn.slot = slot;
            worn.max_durability = most;
            worn.durability = 0;
            return worn;
        };
        auto& blade_worn = battered("gis", d2d::d2s::body_location::kRightArm, 24);
        blade_worn.durability = 1;
        blade_worn.props = { { d2d::d2s::kMaxDamagePercent, 0, 300 }, { d2d::d2s::kMinDamagePercent, 0, 300 } };
        battered("ful", d2d::d2s::body_location::kTorso, 70).defense = 160;
        const auto& header = world.lead().character.header;
        const int blade = d2d::rules::repair_cost(data->rules, items[0], "charsi", header), plate = d2d::rules::repair_cost(data->rules, items[1], "charsi", header);
        purse(world, 32, blade + plate / 2);                                       // under 100 gold a level
        std::printf("a weapon mends for %d, its armour for %d\n", blade, plate);
        std::fflush(stdout);
        assert(blade > 0 && plate > blade * 2);
        d2d::autopilot::Brain runner;
        runner.set_enabled(true);
        std::uint32_t now = 60 * kTickMs;
        bool mended = false;
        for (int tick = 0; tick < 4000 && in_town(world.level) && !mended; ++tick, now += kTickMs) {
            std::vector<Order> orders;
            auto decision = runner.tick_party(world);
            for (auto& command : decision.commands) orders.push_back({ world.lead().id, std::move(command) });
            world.tick(orders, now + kTickMs, now);
            mended = std::ranges::any_of(items, [](const d2d::d2s::Item& item) { return item.code == "gis" && item.durability > 1; });
        }
        std::printf("short of the price for all: weapon mended %d\n", int(mended));
        std::fflush(stdout);
        assert(mended);
        std::puts("OK: short of the price for all, the weapon alone is mended");
    }
    {
        // No weapon at all, the rest whole, and bags full of magic things nobody can read: two hours with her fists, 1,277
        // gold on her and no room for a javelin. They go to the smith; a rare one stays.
        World world(&*data, -1, -1);
        world.enter(make(d2d::d2s::kAmazon, "Laden"));
        world.lead().autopiloted = true;
        purse(world, 13, 300);
        auto& items = world.lead().character.items;
        std::erase_if(items, [](const d2d::d2s::Item& item) { return item.location != place::kEquipped || item.slot == d2d::d2s::body_location::kRightArm; });
        for (int column = 0; column < 10; column += 2)
            for (int row = 0; row < 4; row += 2) {
                auto& cap = items.emplace_back(thing("cap"));
                cap.id = 9100 + column * 4 + row;
                cap.quality = column == 0 && row == 0 ? 6 : 4;
                cap.identified = false;
                cap.column = column;
                cap.row = row;
            }
        assert(unarmed(world));
        d2d::autopilot::Brain runner;
        runner.set_enabled(true);
        std::uint32_t now = 60 * kTickMs;
        for (int tick = 0; tick < 4000 && in_town(world.level) && unarmed(world); ++tick, now += kTickMs) {
            std::vector<Order> orders;
            auto decision = runner.tick_party(world);
            for (auto& command : decision.commands) orders.push_back({ world.lead().id, std::move(command) });
            world.tick(orders, now + kTickMs, now);
        }
        const auto rares = std::ranges::count_if(items, [](const d2d::d2s::Item& item) { return item.code == "cap" && item.quality == 6; });
        std::printf("bags full of the unread: armed %d, %d caps left, %d rare\n", int(!unarmed(world)), int(std::ranges::count(items, "cap", &d2d::d2s::Item::code)), int(rares));
        std::fflush(stdout);
        assert(!unarmed(world) && rares == 1);
        std::puts("OK: what can't be read is sold for a weapon");
    }
    {
        // Bags full of rare finds to keep: they go to the stash first, or nothing the smith has fits.
        World world(&*data, -1, -1);
        world.enter(make(d2d::d2s::kBarbarian, "Keeper"));
        world.lead().autopiloted = true;
        purse(world, 13, 20000);
        auto& items = world.lead().character.items;
        std::erase_if(items, [](const d2d::d2s::Item& item) { return item.location != place::kEquipped; });
        for (int column = 0; column < 10; column += 2)
            for (int row = 0; row < 4; row += 2) {
                auto& cap = items.emplace_back(thing("cap"));
                cap.id = 9100 + column * 4 + row;
                cap.quality = 6;
                cap.column = column;
                cap.row = row;
            }
        const auto in_hand = [&] {
            const auto held = std::ranges::find_if(items, [](const d2d::d2s::Item& item) { return item.location == place::kEquipped && item.slot == d2d::d2s::body_location::kRightArm; });
            return held == items.end() ? std::string("nothing") : held->code;
        };
        const auto before = in_hand();
        d2d::autopilot::Brain runner;
        runner.set_enabled(true);
        std::uint32_t now = 60 * kTickMs;
        for (int tick = 0; tick < 4000 && in_town(world.level) && in_hand() == before; ++tick, now += kTickMs) {
            std::vector<Order> orders;
            auto decision = runner.tick_party(world);
            for (auto& command : decision.commands) orders.push_back({ world.lead().id, std::move(command) });
            world.tick(orders, now + kTickMs, now);
        }
        const auto put_by = std::ranges::count_if(items, [](const d2d::d2s::Item& item) { return item.panel == d2d::d2s::item_panel::kStash && item.location == place::kStored; });
        std::printf("bags full of rares: %s, then %s, %d in the stash\n", before.c_str(), in_hand().c_str(), int(put_by));
        std::fflush(stdout);
        assert(in_hand() != before && put_by > 0);
        std::puts("OK: what's kept goes to the stash before the shops");
    }
    {
        World world(&*data, -1, -1);
        world.enter(make(d2d::d2s::kNecromancer, "Poor"));
        world.lead().autopiloted = true;
        purse(world, 10, 400);
        std::erase_if(world.lead().character.items, [](const d2d::d2s::Item& item) { return item.location != place::kEquipped; });
        d2d::autopilot::Brain runner;
        runner.set_enabled(true);
        std::uint32_t now = 60 * kTickMs;
        for (int tick = 0; tick < 4000 && in_town(world.level); ++tick, now += kTickMs) {
            std::vector<Order> orders;
            auto decision = runner.tick_party(world);
            for (auto& command : decision.commands) orders.push_back({ world.lead().id, std::move(command) });
            world.tick(orders, now + kTickMs, now);
        }
        int scrolls = 0, healing = 0;
        for (const auto& item : world.lead().character.items) {
            if (item.code == "tsc" || item.code == "tbk") scrolls += std::max(item.quantity, 1);
            if (item.code == "hp1") ++healing;
        }
        std::printf("out of town %d with %d ways home, %d healing potions, %d gold\n", int(!in_town(world.level)), scrolls, healing, int(world.lead().character.stats.get(d2d::d2s::kGold)));
        std::fflush(stdout);
        assert(!in_town(world.level) && scrolls > 0 && healing >= 3);
        std::puts("OK: a poor hero buys a way home before the last of the potions");
    }
    {
        // The parts of a guard's polearm, for the Cube he doesn't use alone: no reason to carry them.
        World world(&*data, -1, -1);
        world.enter(make(d2d::d2s::kBarbarian, "Alone"));
        world.lead().autopiloted = true;
        purse(world, 20, 50000);
        for (const auto& row : data->rules.hirelings)
            if (world.lead().character.header.merc_seed == 0 && row.version >= 100 && row.difficulty == 1 && d2d::autopilot::guard_with(world, row.id, 20, {})) {
                world.lead().character.header.merc_seed = 77;
                world.lead().character.header.merc_type = decltype(world.lead().character.header.merc_type)(row.id);
            }
        auto& items = world.lead().character.items;
        items.push_back(thing("box"));
        items.push_back(thing("kri"));
        items.back().id = 9003;
        world.act_as(world.lead());
        assert(!d2d::autopilot::polearm_part(world, items.back()));
        world.join(make(d2d::d2s::kSorceress, "Other")).offline_follower = true;
        world.act_as(world.lead());
        assert(d2d::autopilot::polearm_part(world, *std::ranges::find(world.lead().character.items, 9003, &d2d::d2s::Item::id)));
        std::puts("OK: alone he carries nothing for the Cube");
    }
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kDruid, "Young"));
    purse(world, 11, 0);
    assert(!casts_spells(world));
    purse(world, 12, 0);
    assert(casts_spells(world));
    std::puts("OK: a Druid arms himself as a fighter till Fissure");
    {
        // Rich, broken in the hand and her bags full: potions that wouldn't go in kept her from the healer's javelins.
        World laden(&*data, -1, -1);
        laden.enter(make(d2d::d2s::kAmazon, "Laden"));
        laden.lead().autopiloted = true;
        purse(laden, 40, 90000);
        laden.lead().character.stats.values[d2d::d2s::kStr] = 80;
        laden.lead().character.stats.values[d2d::d2s::kDex] = 80;
        const auto* harrogath = data->level(d2d::rules::level_ids::kHarrogath);
        assert(harrogath);
        laden.arrive(harrogath, harrogath->start.first, harrogath->start.second, "Harrogath");
        auto& bags = laden.lead().character.items;
        for (auto& item : bags)
            if (item.location == place::kEquipped && item.slot == d2d::d2s::body_location::kRightArm) { item.ethereal = true; item.durability = 0; }
        std::erase_if(bags, [](const d2d::d2s::Item& item) { return item.location != place::kEquipped; });
        for (int filled = 0; filled < 40; ++filled) {
            auto potion = thing(filled < 8 ? "mp5" : "rvl");
            potion.id = 9100 + filled;
            potion.durability = potion.max_durability = 0;
            potion.column = filled / 4;
            potion.row = filled % 4;
            bags.push_back(std::move(potion));
        }
        assert(unarmed(laden) && d2d::autopilot::free_cells(laden) == 0);
        d2d::autopilot::Brain shopper;
        shopper.set_enabled(true);
        std::uint32_t clock = 60 * kTickMs;
        int ticks = 0, seller = -1;
        for (; ticks < 4000 && in_town(laden.level) && unarmed(laden); ++ticks, clock += kTickMs) {
            std::vector<Order> orders;
            if (const int npc = laden.lead().store.npc; npc >= 0) seller = harrogath->npcs[std::size_t(npc)].hc_idx;
            auto decision = shopper.tick_party(laden);
            for (auto& command : decision.commands) orders.push_back({ laden.lead().id, std::move(command) });
            laden.tick(orders, clock + kTickMs, clock);
        }
        std::printf("bags full: armed %d after %d ticks, by %d\n", int(!unarmed(laden)), ticks, seller);
        std::fflush(stdout);
        assert(!unarmed(laden) && seller == d2d::rules::monster_ids::kMalah);
        std::puts("OK: a weapon before potions, bags full or not");
    }
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_penniless: %s\n", error.what());
    return 1;
}
