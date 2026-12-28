// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// What a lone Barbarian does for Honor in his hands (d2d's own): a plain Divine Scepter Larzuk gives five sockets is kept and
// taken to him, a difficulty down too; then the runes, El, Ith and Tir at Normal's Countess, Amn and Sol at
// Nightmare's; then the word. Nothing for another hero, in a party, for a flail, or for a weapon that can't be mended.

#include <autopilot.hpp>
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
    d2d::rules::Rng rng(seed);
    const auto make = [&](int cls, const char* name) {
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.stats.values[d2d::d2s::kLevel] = 60;
        character.stats.values[d2d::d2s::kGold] = 60000;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kBarbarian, "Fighter"));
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
    lead.character.header.difficulty = { 0, 0x80, 0 };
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

    std::erase_if(lead.character.items, [](const auto& item) { return item.location == d2d::d2s::item_location::kEquipped; });
    give("wsp", 60, d2d::d2s::body_location::kRightArm);
    give("wsp", 60, d2d::d2s::body_location::kLeftArm);
    const auto& ids = data->skills.class_ids[std::size_t(d2d::d2s::kBarbarian)];
    auto& swing = stats.skills[std::size_t(std::ranges::find(ids, data->skills.by_name.at("Double Swing")) - ids.begin())];
    auto& siege = lead.character.header.quests[1];
    const int flail = give("fla"), scepter = give("9ws"), low = give("9ws", 20), brittle = give("9ws");
    find(brittle)->ethereal = true;

    // Larzuk's to do: only for two weapons, once he owes it, at an item level of five sockets, and not an ethereal one.
    quest::set(siege, Siege::kQuest, 1);
    assert(!d2d::autopilot::sockets_waiting(world, 1));
    swing = 6;
    assert(d2d::autopilot::sockets_waiting(world, 1) && d2d::autopilot::socketing_base(world) == scepter);
    assert(d2d::autopilot::fate_of(world, *find(scepter)) == ItemFate::keep && d2d::autopilot::fate_of(world, *find(flail)) != ItemFate::keep);
    assert(d2d::autopilot::fate_of(world, *find(low)) != ItemFate::keep && d2d::autopilot::fate_of(world, *find(brittle)) != ItemFate::keep);
    stats.values[d2d::d2s::kLevel] = 26;            // Sol asks for 27
    assert(!d2d::autopilot::sockets_waiting(world, 1));
    stats.values[d2d::d2s::kLevel] = 60;
    drop(low);
    drop(flail);
    drop(brittle);
    assert(d2d::autopilot::honor_runes_short(world, true) == 0 && !d2d::autopilot::rune_kept(world, "r21"));

    // From Hell he goes back to him.
    lead.character.header.difficulty = { 0, 0, 0x80 };
    quest::set(lead.character.header.quests[2], d2d::rules::DenQuest::kQuest, 2);
    settle(areas::kRogueEncampment);
    assert(play(6000, [](const auto&, const auto& decision) { return decision.action == ClientAction::previous_difficulty; }));
    lead.character.header.difficulty = { 0, 0x80, 0 };
    quest::set(siege, d2d::rules::EveQuest::kQuest, 0);
    settle(areas::kHarrogath);
    assert(play(4000, [&](const auto&, const auto&) { return find(scepter) && find(scepter)->sockets == 5; }));
    assert(quest::bit(siege, Siege::kQuest, 0) && !d2d::autopilot::sockets_waiting(world, 1));
    assert(d2d::autopilot::fate_of(world, *find(scepter)) == ItemFate::keep);

    // El, Ith and Tir from Normal's Countess, the others from Nightmare's; without her waypoint nowhere.
    assert(d2d::autopilot::honor_runes_short(world, true) == 3 && d2d::autopilot::honor_runes_short(world, false) == 2);
    const auto goes_down = [&] { return play(3000, [](const auto&, const auto& decision) { return decision.action == ClientAction::previous_difficulty; }); };
    const auto countess = [&] { return play(3000, [](const auto& brain, const auto&) { return brain.status().objective == "Countess"; }); };
    quest::set(lead.character.header.quests[1], d2d::rules::DenQuest::kQuest, 2);
    settle(areas::kRogueEncampment);
    assert(!goes_down());
    const int marsh = waypoint_index(*data, areas::kBlackMarsh);
    const auto light = [&](std::size_t difficulty) { lead.character.header.waypoints[difficulty][std::size_t(marsh >> 3)] |= std::uint8_t(1 << (marsh & 7)); };
    light(0);
    settle(areas::kRogueEncampment);
    assert(goes_down());
    for (const char* rune : { "r01", "r06", "r03" }) give(rune);
    assert(d2d::autopilot::honor_runes_short(world, true) == 0 && d2d::autopilot::rune_kept(world, "r01"));
    light(1);
    settle(areas::kRogueEncampment);
    assert(countess());
    lead.character.header.difficulty = { 0, 0, 0x80 };
    settle(areas::kRogueEncampment);
    assert(goes_down());

    // All five: the word, and into his hand.
    for (const char* rune : { "r11", "r12" }) give(rune);
    assert(d2d::autopilot::honor_runes_short(world, false) == 0);
    settle(areas::kRogueEncampment);
    assert(play(3000, [&](const auto&, const auto&) {
        const auto* made = find(scepter);
        return made && made->runeword && made->location == d2d::d2s::item_location::kEquipped; }));
    // A second for the other hand, but in a party the runes are others'.
    quest::set(siege, Siege::kQuest, 1);
    assert(d2d::autopilot::sockets_waiting(world, 1));
    world.join(make(d2d::d2s::kSorceress, "Friend")).offline_follower = true;
    world.act_as(world.lead());
    assert(!d2d::autopilot::sockets_waiting(world, 1));
    std::puts("OK: a lone Barbarian's Honor: Larzuk's sockets, the Countess's runes, the word in his hand");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_lone_honor: %s\n", error.what());
    return 1;
}
