// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Alone in Hell a Barbarian sings: his points are reset for War Cry, some go to Energy, he counts as a caster, and he
// makes himself two Spirits and holds one in each hand; back in Nightmare for gold he earns it from the Countess while their runes are short. With Frenzy, before Hell or in a party none of it.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <quests.hpp>
#include <runewords.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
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
    namespace areas = d2d::rules::level_ids;
    namespace quest = d2d::rules::quest;
    using d2d::autopilot::ClientAction;
    using d2d::autopilot::ItemFate;
    using Siege = d2d::rules::SiegeQuest;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    data->rules.ladder_runewords = true;
    d2d::rules::Rng rng(seed);
    const auto make = [&](int cls, const char* name) {
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.stats.values[d2d::d2s::kLevel] = 72;
        character.stats.values[d2d::d2s::kGold] = 60000;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kBarbarian, "Singer"));
    auto& lead = world.lead();
    lead.autopiloted = true;
    auto& stats = lead.character.stats;
    stats.values[d2d::d2s::kStr] = stats.values[d2d::d2s::kDex] = 110;
    const auto settle = [&](int area) {
        const auto* level = data->level(area);
        assert(level);
        world.arrive(level, level->start.first, level->start.second, "town");
        world.act_as(lead);
    };
    settle(areas::kHarrogath);
    lead.character.header.difficulty = { 0, 0, 0x80 };
    int next_id = 9000;
    const auto give = [&](const char* code, int item_level = 60, int slot = 0) {
        d2d::d2s::Item item;
        item.id = ++next_id;
        item.code = code;
        item.quality = 2;
        item.identified = true;
        item.ilvl = item_level;
        item.location = slot ? d2d::d2s::item_location::kEquipped : d2d::d2s::item_location::kStored;
        item.panel = slot ? 0 : d2d::d2s::item_panel::kInventory;
        item.slot = slot;
        if (d2d::rules::info_of(data->rules, item)->kind != 0) item.durability = item.max_durability = 40;
        if (!slot) {
            const auto [column, row] = d2d::autopilot::room_in(world, d2d::d2s::item_panel::kInventory, item);
            assert(column >= 0);
            item.column = column;
            item.row = row;
        }
        lead.character.items.push_back(std::move(item));
        return next_id;
    };
    const auto find = [&](int item_id) -> d2d::d2s::Item* {
        const auto found = std::ranges::find(lead.character.items, item_id, &d2d::d2s::Item::id);
        return found == lead.character.items.end() ? nullptr : &*found;
    };
    const auto drop = [&](int item_id) { std::erase_if(lead.character.items, [&](const auto& item) { return item.id == item_id; }); };
    std::uint32_t now = 1000;
    // A new game's autopilot, till `stop` says so; false after `most` ticks.
    const auto play = [&](int most, auto&& stop) {
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        for (int tick = 0; tick < most; ++tick) {
            const auto decision = brain.tick_party(world);
            world.act_as(lead);
            if (stop(brain, decision)) return true;
            std::vector<Order> orders;
            for (const auto& order : decision.commands) orders.push_back({ lead.id, order });
            world.tick(orders, now + kTickMs, now);
            now += kTickMs;
            world.act_as(lead);
        }
        return false;
    };

    const auto learn = [&](const char* name, int points) {
        const auto& ids = data->skills.class_ids[std::size_t(d2d::d2s::kBarbarian)];
        stats.skills[std::size_t(std::ranges::find(ids, data->skills.by_name.at(name)) - ids.begin())] = std::uint8_t(points);
    };
    std::erase_if(lead.character.items, [](const auto& item) { return item.location == d2d::d2s::item_location::kEquipped; });
    learn("Double Swing", 6);
    learn("Frenzy", 20);
    learn("Mace Mastery", 20);
    learn("War Cry", 1);
    stats.values[d2d::d2s::kDex] = 50;
    stats.values[d2d::d2s::kEne] = 10;
    stats.values[d2d::d2s::kStatPts] = 5;
    auto snap = d2d::autopilot::snapshot_from(world);
    assert(snap.difficulty == 2 && d2d::autopilot::gains_by_reset(snap) && d2d::autopilot::next_stat(snap) == 1);
    assert(!d2d::autopilot::casts_spells(world) && d2d::autopilot::swings_both(world, lead));
    snap.difficulty = 1;
    assert(!d2d::autopilot::gains_by_reset(snap) && d2d::autopilot::next_stat(snap) == 3);
    // Nightmare's Akara does it as well once Baal has fallen there.
    quest::set(lead.character.header.quests[1], d2d::rules::EveQuest::kQuest, 0);
    assert(d2d::autopilot::gains_by_reset(snap));
    quest::set(lead.character.header.quests[1], d2d::rules::kRespecQuest, 1);
    snap.quests = lead.character.header.quests[1];
    assert(d2d::autopilot::wants_respec(snap));
    std::puts("OK: a reset for War Cry, from Nightmare's Baal on");

    stats.skills = {};
    learn("War Cry", 20);
    assert(d2d::autopilot::casts_spells(world) && !d2d::autopilot::swings_both(world, lead) && d2d::autopilot::fills_both(world, lead));
    snap = d2d::autopilot::snapshot_from(world);
    snap.difficulty = 1;
    assert(d2d::autopilot::next_stat(snap) == 1);
    std::puts("OK: a singer still, back in Nightmare");

    // Back in Nightmare for gold: from the Countess, who has a Spirit's runes too. Not with the runes, nor with a full purse.
    {
        const auto header = lead.character.header;
        const auto items = lead.character.items;
        lead.character.header.difficulty = { 0x04, 0x84, 0 };
        for (std::size_t index = 0; index < 39; ++index) lead.character.header.waypoints[1][index >> 3] |= std::uint8_t(1 << (index & 7));
        const auto sought = [&](int gold) {
            stats.values[d2d::d2s::kGold] = gold;
            stats.values[d2d::d2s::kGoldBank] = 0;
            settle(areas::kHarrogath);
            const bool found = play(1500, [&](const auto& brain, const auto&) { return brain.status().objective == "Countess"; });
            std::printf("gold %d: Countess %d\n", gold, int(found));
            std::fflush(stdout);
            return found;
        };
        assert(d2d::autopilot::spirit_runes_short(world) && sought(9000) && !sought(60000));
        lead.character.items = items;
        for (const char* rune : { "r07", "r10", "r09", "r11" }) static_cast<void>(give(rune));
        assert(!d2d::autopilot::spirit_runes_short(world) && !sought(9000));
        lead.character.header = header;
        lead.character.items = items;
        stats.values[d2d::d2s::kGold] = 60000;
        settle(areas::kHarrogath);
        std::puts("OK: gold from the Countess while a Spirit's runes are short");
    }

    // Two swords, runes for both: one Spirit in each hand, and no third.
    for (int count = 0; count < 3; ++count) {
        auto& sword = *find(give("crs"));
        sword.socketed = true;
        sword.sockets = 4;
    }
    for (int set = 0; set < 3; ++set)
        for (const char* rune : { "r07", "r10", "r09", "r11" }) static_cast<void>(give(rune));
    const auto held = [&](int slot) {
        return std::ranges::any_of(lead.character.items, [&](const auto& item) {
            return item.runeword && item.code == "crs" && item.location == d2d::d2s::item_location::kEquipped && item.slot == slot; }); };
    constexpr int kTicks = 3000;
    const bool both = play(kTicks, [&](const auto&, const auto&) { return held(d2d::d2s::body_location::kRightArm) && held(d2d::d2s::body_location::kLeftArm); });
    std::printf("right %d, left %d\n", int(held(d2d::d2s::body_location::kRightArm)), int(held(d2d::d2s::body_location::kLeftArm)));
    assert(both);
    static_cast<void>(play(500, [](const auto&, const auto&) { return false; }));
    assert(std::ranges::count_if(lead.character.items, [](const auto& item) { return item.runeword; }) == 2);
    std::puts("OK: a Spirit in each hand, and no third");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_lone_singer: %s\n", error.what());
    return 1;
}
