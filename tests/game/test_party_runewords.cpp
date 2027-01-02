// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party's runewords (d2d's own: rune_kept, base_wanted, make_word, arm_mercenary): runes needed are kept
// when gold is short, brought to whoever has the base, a caster first, set and worn; the mercenary gets Insight with
// ladder_runewords on and the helm that steals the most life, a follower's find too; Nightmare's guard freezes.
// A leader a person plays keeps their runes, and their mercenary its unique.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <merc.hpp>
#include <quests.hpp>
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
    using d2d::autopilot::fate_of;
    using d2d::autopilot::ItemFate;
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
    const auto* camp = data->level(d2d::rules::level_ids::kRogueEncampment);
    assert(camp);
    world.arrive(camp, camp->start.first, camp->start.second, "Rogue Encampment");
    world.act_as(lead);
    int next_id = 9000;
    const auto give = [&](World::Player& hero, const char* code, int sockets = 0, int quality = 2) {
        d2d::d2s::Item item;
        item.id = ++next_id;
        item.code = code;
        item.quality = quality;
        item.identified = true;
        item.ilvl = 40;
        item.sockets = sockets;
        item.socketed = sockets > 0;
        if (item.code.front() != 'r' || item.code.size() != 3) item.durability = item.max_durability = 40;
        item.location = d2d::d2s::item_location::kStored;
        item.panel = d2d::d2s::item_panel::kInventory;
        world.act_as(hero);
        const auto [column, row] = d2d::autopilot::room_in(world, d2d::d2s::item_panel::kInventory, item);
        assert(column >= 0);
        item.column = column;
        item.row = row;
        hero.character.items.push_back(std::move(item));
        world.act_as(lead);
        return next_id;
    };
    const auto find = [](World::Player& hero, int item_id) -> d2d::d2s::Item* {
        const auto found = std::ranges::find(hero.character.items, item_id, &d2d::d2s::Item::id);
        return found == hero.character.items.end() ? nullptr : &*found;
    };
    std::uint32_t now = 1000;
    const auto run = [&](World::Player& hero, const std::vector<Command>& orders) {
        std::vector<Order> given;
        for (const auto& order : orders) given.push_back({ hero.id, order });
        world.tick(given, now + kTickMs, now);
        now += kTickMs;
        world.act_as(lead);
    };

    // Led by hand: the leader's runes stay theirs, whoever has a base for them.
    const int own_tal = give(lead, "r07"), own_eth = give(lead, "r05"), waiting = give(barbarian, "qui", 2);
    world.act_as(barbarian);
    assert(d2d::autopilot::make_word(world).empty());
    world.act_as(lead);
    assert(find(lead, own_tal) && find(lead, own_eth));
    lead.character.items.clear();
    assert(find(barbarian, waiting));
    barbarian.character.items.clear();
    lead.autopiloted = true;

    // One Tal and one Eth, the Barbarian's: the Sorceress' armor comes first.
    lead.character.stats.values[d2d::d2s::kGold] = 100;
    const int tal = give(barbarian, "r07"), eth = give(barbarian, "r05"), spare = give(barbarian, "r01");
    world.act_as(barbarian);
    assert(d2d::autopilot::rune_kept(world, "r07") && fate_of(world, *find(barbarian, tal)) != ItemFate::sell);
    assert(fate_of(world, *find(barbarian, eth)) != ItemFate::sell && fate_of(world, *find(barbarian, spare)) == ItemFate::sell);
    world.act_as(lead);
    const int armor = give(lead, "qui", 2), second = give(lead, "qui", 2), other = give(barbarian, "qui", 2);
    assert(fate_of(world, *find(lead, armor)) == ItemFate::keep && fate_of(world, *find(lead, second)) != ItemFate::keep);
    world.act_as(barbarian);
    assert(d2d::autopilot::base_wanted(world, *find(barbarian, other)) && d2d::autopilot::make_word(world).empty());
    world.act_as(lead);
    run(lead, d2d::autopilot::make_word(world));
    assert(find(lead, armor)->runeword && !find(barbarian, tal) && !find(barbarian, eth));
    assert(fate_of(world, *find(lead, armor)) == ItemFate::wear);

    // The guard Nightmare's Act 2 hires out with Holy Freeze, and Insight in its hand.
    int hire_id = -1;
    for (const auto& row : data->rules.hirelings)
        if (row.version >= 100 && row.difficulty == 2 && d2d::autopilot::guard_with(world, row.id, 40, "Holy Freeze")) hire_id = row.id;
    assert(hire_id >= 0 && !d2d::autopilot::guard_with(world, hire_id, 40, "Thorns"));
    lead.character.header.merc_seed = 77;
    lead.character.header.merc_type = std::uint16_t(hire_id);
    lead.character.header.merc_exp = 100 * 41 * 40 * 40;
    world.spawn_merc();
    assert(lead.merc);
    std::printf("guard %d level %d str %d\n", hire_id, lead.merc_st.level, lead.merc_st.str);
    const int polearm = give(lead, "hal", 4);
    for (const char* rune : { "r08", "r03", "r07", "r12" }) give(barbarian, rune);
    assert(!d2d::autopilot::base_wanted(world, *find(lead, polearm)) && d2d::autopilot::make_word(world).empty());      // the ladder's
    data->rules.ladder_runewords = true;
    assert(d2d::autopilot::base_wanted(world, *find(lead, polearm)));
    assert(d2d::autopilot::make_word(world).empty());                    // in Normal the Tal is the Barbarian's armor's
    lead.character.header.difficulty = { 0, 0x80, 0 };                   // Nightmare
    assert(lead.character.header.active_difficulty() == 1);
    run(lead, d2d::autopilot::make_word(world));
    assert(find(lead, polearm)->runeword && fate_of(world, *find(lead, polearm)) == ItemFate::keep);
    run(lead, d2d::autopilot::arm_mercenary(world));
    assert(!find(lead, polearm) && std::ranges::contains(lead.character.merc_items, polearm, &d2d::d2s::Item::id));

    // A unique it wears with no life to steal is someone's gift.
    auto& gift = lead.character.merc_items.emplace_back();
    gift.id = ++next_id;
    gift.code = "hlm";
    gift.quality = 7;
    gift.identified = true;
    gift.location = d2d::d2s::item_location::kEquipped;
    gift.slot = d2d::d2s::body_location::kHead;
    assert(!d2d::autopilot::outfitted_here(world, lead));
    const int tempting = give(lead, "hlm", 0, 7);
    find(lead, tempting)->props.push_back({ .stat = d2d::d2s::kLifeDrainMinDamage, .value = 3 });
    assert(!d2d::autopilot::for_mercenary(world, *find(lead, tempting)));
    std::erase_if(lead.character.items, [&](const auto& item) { return item.id == tempting; });
    lead.character.merc_items.pop_back();
    assert(d2d::autopilot::outfitted_here(world, lead));

    // Helms: the Barbarian's find goes over, and one that steals less stays off.
    const int helm = give(barbarian, "hlm", 0, 7), weaker = give(lead, "hlm", 0, 7);
    find(barbarian, helm)->props.push_back({ .stat = d2d::d2s::kLifeDrainMinDamage, .value = 8 });
    find(lead, weaker)->props.push_back({ .stat = d2d::d2s::kLifeDrainMinDamage, .value = 4 });
    run(lead, d2d::autopilot::arm_mercenary(world));
    run(lead, d2d::autopilot::arm_mercenary(world));
    for (int turn = 0; turn < 2 && lead.held; ++turn) {
        const auto [column, row] = d2d::autopilot::room_in(world, d2d::d2s::item_panel::kInventory, *lead.held);
        run(lead, { cmd::ToGrid{ d2d::d2s::item_panel::kInventory, column, row } });
        run(lead, d2d::autopilot::arm_mercenary(world));
    }
    assert(std::ranges::contains(lead.character.merc_items, helm, &d2d::d2s::Item::id) && find(lead, weaker));
    assert(d2d::autopilot::arm_mercenary(world).empty());

    // A Stealth still wanted and no Eth: back to Normal's Countess, once her waypoint's lit; with the runes, no more.
    lead.character.header.difficulty = { 0x80, 0, 0 };
    d2d::rules::quest::set(lead.character.header.quests[0], d2d::rules::DenQuest::kQuest, 2);        // the Den's given: nobody to talk to
    for (auto* hero : { &lead, &barbarian }) hero->character.stats.values[d2d::d2s::kGold] = 20000;           // broke, they'd earn some first
    const auto objective = [&](int ticks = 3000) {
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        for (int tick = 0; tick < ticks; ++tick) {
            auto orders = brain.tick_party(world).commands;
            world.act_as(lead);
            if (brain.status().objective == "Countess") return true;
            run(lead, orders);
        }
        return false;
    };
    assert(d2d::autopilot::stealth_runes_short(world) > 0 && !objective());
    world.set_waypoint(waypoint_index(*data, d2d::rules::level_ids::kBlackMarsh));
    assert(objective(15000));                                       // she clears the Den she stands in first
    // Another is on the way to her already: she's left to that one.
    world.split_levels = true;
    world.runner_id = barbarian.id;
    assert(!objective());
    world.split_levels = false;
    world.runner_id = -1;
    give(barbarian, "r07");
    give(barbarian, "r05");
    assert(d2d::autopilot::stealth_runes_short(world) == 0 && !objective());
    std::puts("OK: runes to the base, a caster's first, and the mercenary armed");

    // A hero alone kills the Countess once for the story, at level 10.
    {
        World alone(&*data, -1, -1);
        alone.enter(make(d2d::d2s::kSorceress, "Alone"));
        auto& hero = alone.lead();
        hero.autopiloted = true;
        alone.arrive(camp, camp->start.first, camp->start.second, "Rogue Encampment");
        alone.act_as(hero);
        auto& header = hero.character.header;
        const auto past = [](const d2d::autopilot::Errand& errand) { return errand.label != "Countess" && errand.label != "Andariel" && errand.label != "Level up"; };
        const auto story_at = [&](int level) {
            hero.character.stats.values[d2d::d2s::kLevel] = level;
            return std::string(d2d::autopilot::next_errand(alone, past).label);
        };
        for (const int quest : { d2d::rules::DenQuest::kQuest, d2d::rules::BurialQuest::kQuest, d2d::rules::CainQuest::kQuest }) d2d::rules::quest::set(header.quests[0], quest, 0);
        assert(story_at(9) != "Countess" && story_at(10) == "Countess");
        d2d::rules::quest::set(header.quests[0], d2d::rules::TowerQuest::kQuest, 0);
        assert(story_at(10) != "Countess");
        hero.character.stats.values[d2d::d2s::kLevel] = 17;
        // The base waits for its runes in the stash as well as in the bags.
        const auto put = [&](const char* code, int sockets, int grid) {
            auto& item = hero.character.items.emplace_back();
            item.id = ++next_id;
            item.code = code;
            item.quality = 2;
            item.identified = true;
            item.sockets = sockets;
            item.socketed = sockets > 0;
            if (sockets > 0) item.durability = item.max_durability = 20;
            item.location = d2d::d2s::item_location::kEquipped;          // out of the grids while its spot is found
            const auto [column, row] = d2d::autopilot::room_in(alone, grid, item);
            assert(column >= 0);
            item.location = d2d::d2s::item_location::kStored;
            item.panel = grid;
            item.column = column;
            item.row = row;
            return item.id;
        };
        std::erase_if(hero.character.items, [](const auto& item) { return item.location == d2d::d2s::item_location::kStored; });
        const int quilted = put("qui", 2, d2d::d2s::item_panel::kStash);
        put("r07", 0, d2d::d2s::item_panel::kStash);
        put("r05", 0, d2d::d2s::item_panel::kStash);
        std::vector<Order> orders;
        for (const auto& command : d2d::autopilot::make_word(alone)) orders.push_back({ hero.id, command });
        alone.tick(orders, now + kTickMs, now);
        now += kTickMs;
        assert(std::ranges::find(hero.character.items, quilted, &d2d::d2s::Item::id)->runeword);
        std::puts("OK: Stealth from a base in the stash");
    }

    // Steel for each hand of a Barbarian with two weapons, and no third; its runes are kept for it when gold is short.
    {
        World alone(&*data, -1, -1);
        alone.enter(make(d2d::d2s::kBarbarian, "Alone"));
        auto& hero = alone.lead();
        hero.autopiloted = true;
        alone.arrive(camp, camp->start.first, camp->start.second, "Rogue Encampment");
        alone.act_as(hero);
        auto& items = hero.character.items;
        items.clear();
        hero.character.stats.values[d2d::d2s::kGold] = 100;
        hero.character.stats.values[d2d::d2s::kGoldBank] = 0;
        const auto put = [&](const char* code, int sockets, int slot = 0) {
            d2d::d2s::Item item;
            item.id = ++next_id;
            item.code = code;
            item.quality = 2;
            item.identified = true;
            item.ilvl = 20;
            item.sockets = sockets;
            item.socketed = sockets > 0;
            if (item.code.front() != 'r') item.durability = item.max_durability = 40;
            item.location = slot ? d2d::d2s::item_location::kEquipped : d2d::d2s::item_location::kStored;
            item.slot = slot;
            item.panel = d2d::d2s::item_panel::kInventory;
            if (!slot) {
                const auto [column, row] = d2d::autopilot::room_in(alone, d2d::d2s::item_panel::kInventory, item);
                assert(column >= 0);
                item.column = column;
                item.row = row;
            }
            items.push_back(std::move(item));
            return next_id;
        };
        put("scp", 0, d2d::d2s::body_location::kRightArm);
        put("scp", 0, d2d::d2s::body_location::kLeftArm);
        put("r01", 0);
        assert(!d2d::autopilot::rune_kept(alone, "r01"));                            // one weapon and a shield
        const auto& ids = data->skills.class_ids[std::size_t(d2d::d2s::kBarbarian)];
        hero.character.stats.skills[std::size_t(std::ranges::find(ids, data->skills.by_name.at("Double Swing")) - ids.begin())] = 6;
        assert(d2d::autopilot::rune_kept(alone, "r01"));
        const auto obey = [&](const std::vector<Command>& commands) {
            std::vector<Order> orders;
            for (const auto& command : commands) orders.push_back({ hero.id, command });
            alone.tick(orders, now + kTickMs, now);
            now += kTickMs;
            alone.act_as(hero);
        };
        const auto steels = [&] {
            return std::ranges::count_if(items, [](const auto& item) { return item.runeword && item.location == d2d::d2s::item_location::kEquipped; }); };
        for (int made = 1; made <= 2; ++made) {
            if (made == 2) put("r01", 0);
            put("r03", 0);
            const int flail = put("fla", 2);
            assert(d2d::autopilot::base_wanted(alone, *std::ranges::find(items, flail, &d2d::d2s::Item::id)));
            obey(d2d::autopilot::make_word(alone));
            assert(std::ranges::find(items, flail, &d2d::d2s::Item::id)->runeword);
            std::vector<Command> commands;
            assert(d2d::autopilot::equip_upgrade(alone, commands));
            obey(commands);
            assert(steels() == made);
        }
        const int third = put("fla", 2);
        assert(!d2d::autopilot::base_wanted(alone, *std::ranges::find(items, third, &d2d::d2s::Item::id)));
        std::puts("OK: Steel in each of a Barbarian's hands");
    }
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_runewords: %s\n", error.what());
    return 1;
}
