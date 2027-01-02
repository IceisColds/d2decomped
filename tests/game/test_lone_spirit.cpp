// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// What a lone caster does for a Spirit sword (d2d's own): a plain sword Larzuk gives four sockets is
// kept and taken to him, a difficulty down too; then the word goes into her hand. Not for an ethereal sword, nor one of
// more or fewer sockets, nor a Paladin's sword (his is a shield).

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
        character.stats.values[d2d::d2s::kLevel] = 60;
        character.stats.values[d2d::d2s::kGold] = 60000;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kSorceress, "Caster"));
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

    // Her guard's Insight comes first: without a guard's weapon to make, the sword is next.
    std::erase_if(lead.character.items, [](const auto& item) { return item.location == d2d::d2s::item_location::kEquipped; });
    give("sst", 60, d2d::d2s::body_location::kRightArm);
    auto& siege = lead.character.header.quests[1];
    const int many = give("crs"), few = give("wsd"), brittle = give("bsd"), sword = give("bsd");
    find(brittle)->ethereal = true;
    assert(!d2d::autopilot::sockets_waiting(world, 1));
    quest::set(siege, Siege::kQuest, 1);
    assert(d2d::autopilot::sockets_waiting(world, 1));
    const int polearm = give("vou");
    assert(d2d::autopilot::socketing_base(world) == polearm);
    drop(polearm);
    d2d::d2s::Item insight;
    insight.id = ++next_id;
    insight.code = "vou";
    insight.quality = 2;
    insight.identified = true;
    insight.ilvl = 60;
    insight.socketed = true;
    insight.sockets = 4;
    insight.location = d2d::d2s::item_location::kStored;
    insight.panel = d2d::d2s::item_panel::kStash;
    insight.durability = insight.max_durability = 40;
    lead.character.items.push_back(insight);
    assert(d2d::autopilot::sockets_waiting(world, 1) && d2d::autopilot::socketing_base(world) == sword);
    assert(d2d::autopilot::fate_of(world, *find(sword)) == ItemFate::keep);
    for (const int other : { many, few, brittle }) assert(d2d::autopilot::fate_of(world, *find(other)) != ItemFate::keep);
    lead.character.character_class = d2d::d2s::kPaladin;
    assert(d2d::autopilot::socketing_base(world) < 0);
    lead.character.character_class = d2d::d2s::kSorceress;
    for (const int other : { many, few, brittle }) drop(other);

    // From Hell she goes back to him.
    lead.character.header.difficulty = { 0, 0, 0x80 };
    quest::set(lead.character.header.quests[2], d2d::rules::DenQuest::kQuest, 2);
    settle(areas::kRogueEncampment);
    assert(play(6000, [](const auto&, const auto& decision) { return decision.action == ClientAction::previous_difficulty; }));
    lead.character.header.difficulty = { 0, 0x80, 0 };
    quest::set(siege, d2d::rules::EveQuest::kQuest, 0);
    settle(areas::kHarrogath);
    assert(play(4000, [&](const auto&, const auto&) { return find(sword) && find(sword)->sockets == 4; }));
    assert(quest::bit(siege, Siege::kQuest, 0) && !d2d::autopilot::sockets_waiting(world, 1));

    // Its four runes, and a second Tal, since her guard's Insight keeps one: the word, and into her hand.
    drop(insight.id);
    std::erase_if(lead.character.items, [](const auto& item) { return item.code == "mp5"; });
    for (const char* rune : { "r07", "r10", "r09", "r11" }) give(rune);
    assert(d2d::autopilot::runeword_plan(world).base < 0);
    give("r07");
    settle(areas::kRogueEncampment);
    assert(play(3000, [&](const auto&, const auto&) {
        const auto* made = find(sword);
        return made && made->runeword && made->location == d2d::d2s::item_location::kEquipped; }));
    // One is enough.
    lead.character.items.push_back(insight);
    quest::set(siege, Siege::kQuest, 1);
    assert(!d2d::autopilot::sockets_waiting(world, 1));
    // Without it another's due, but not in a party: the runes are others' too.
    drop(sword);
    assert(d2d::autopilot::sockets_waiting(world, 1));
    world.join(make(d2d::d2s::kBarbarian, "Friend")).offline_follower = true;
    world.act_as(world.lead());
    assert(!d2d::autopilot::sockets_waiting(world, 1));
    std::puts("OK: a caster's Spirit: Larzuk's sockets, then the word in her hand");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_lone_spirit: %s\n", error.what());
    return 1;
}
