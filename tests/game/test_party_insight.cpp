// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// What the offline party does for Insight (d2d's own): the leader picks up a plain polearm Larzuk gives four sockets,
// from Act 4 on, and has it socketed before leaving Normal, or goes back from Nightmare for it; Nightmare's Countess
// for the runes once a guard only waits for those; Amn and a chipped amethyst into Sol. Nothing with the switch off.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <crafting.hpp>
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
        character.stats.values[d2d::d2s::kLevel] = 35;
        character.stats.values[d2d::d2s::kGold] = 60000;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kSorceress, "Leader"));
    world.join(make(d2d::d2s::kBarbarian, "Fighter")).offline_follower = true;
    auto& lead = world.lead();
    auto& follower = *world.players.back();
    lead.autopiloted = true;
    const auto settle = [&](int area) {
        const auto* level = data->level(area);
        assert(level);
        world.arrive(level, level->start.first, level->start.second, "town");
        world.act_as(lead);
    };
    settle(areas::kHarrogath);
    int next_id = 9000;
    const auto give = [&](World::Player& hero, const char* code, int item_level = 40, int sockets = 0) {
        d2d::d2s::Item item;
        item.id = ++next_id;
        item.code = code;
        item.quality = 2;
        item.identified = true;
        item.ilvl = item_level;
        item.sockets = sockets;
        item.socketed = sockets > 0;
        item.location = d2d::d2s::item_location::kStored;
        item.panel = d2d::d2s::item_panel::kInventory;
        if (d2d::rules::info_of(data->rules, item)->kind != 0) item.durability = item.max_durability = 40;
        world.act_as(hero);
        const auto [column, row] = d2d::autopilot::room_in(world, d2d::d2s::item_panel::kInventory, item);
        assert(column >= 0);
        item.column = column;
        item.row = row;
        hero.character.items.push_back(std::move(item));
        world.act_as(lead);
        return next_id;
    };
    const auto find = [&](int item_id) -> const d2d::d2s::Item* {
        const auto found = std::ranges::find(lead.character.items, item_id, &d2d::d2s::Item::id);
        return found == lead.character.items.end() ? nullptr : &*found;
    };
    const auto drop = [&](int item_id) { std::erase_if(lead.character.items, [&](const auto& item) { return item.id == item_id; }); };
    std::uint32_t now = 1000;
    // Till `stop` says so; false after `most` ticks.
    const auto play = [&](d2d::autopilot::Brain& brain, int most, auto&& stop) {
        for (int tick = 0; tick < most; ++tick) {
            const auto decision = brain.tick_party(world);
            world.act_as(lead);
            if (stop(decision)) return true;
            std::vector<Order> orders;
            for (const auto& order : decision.commands) orders.push_back({ lead.id, order });
            world.tick(orders, now + kTickMs, now);
            now += kTickMs;
            world.act_as(lead);
        }
        return false;
    };
    auto& siege = lead.character.header.quests[0];

    // A plain voulge is worth something only with the switch on and the reward there; at a low item level it gets three.
    const int voulge = give(lead, "vou"), low = give(lead, "vou", 20);
    quest::set(siege, Siege::kQuest, 1);
    assert(!d2d::autopilot::sockets_waiting(world, 0) && !d2d::autopilot::base_wanted(world, *find(voulge)));
    data->rules.ladder_runewords = true;
    assert(d2d::autopilot::sockets_waiting(world, 0) && d2d::autopilot::socketing_base(world) == voulge);
    assert(d2d::autopilot::fate_of(world, *find(voulge)) == ItemFate::keep && d2d::autopilot::fate_of(world, *find(low)) != ItemFate::keep);
    quest::set(siege, Siege::kQuest, 1, false);
    assert(!d2d::autopilot::sockets_waiting(world, 0) && d2d::autopilot::base_wanted(world, *find(voulge)));     // Shenk's still to come
    auto away = std::move(world.players.back());
    world.players.pop_back();
    world.act_as(lead);
    assert(!d2d::autopilot::base_wanted(world, *find(voulge)));          // alone her bag's for potions till he owes it
    quest::set(siege, Siege::kQuest, 1);
    assert(d2d::autopilot::base_wanted(world, *find(voulge)));
    quest::set(siege, Siege::kQuest, 1, false);
    world.players.push_back(std::move(away));
    world.act_as(lead);
    quest::set(siege, Siege::kQuest, 0);
    assert(!d2d::autopilot::base_wanted(world, *find(voulge)) && d2d::autopilot::fate_of(world, *find(voulge)) != ItemFate::keep);
    quest::set(siege, Siege::kQuest, 0, false);
    quest::set(siege, Siege::kQuest, 1);
    quest::set(siege, Siege::kQuest, 5);                                 // his thanks heard
    auto low_polearm = *find(low);
    low_polearm.id = ++next_id;
    drop(low);

    // Baal's dead: no leaving Normal before Larzuk has seen to it.
    quest::set(siege, d2d::rules::EveQuest::kQuest, 0);
    {
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        assert(play(brain, 4000, [&](const auto& decision) { assert(decision.action == ClientAction::none || find(voulge)->sockets == 4); return find(voulge)->sockets == 4; }));
        assert(quest::bit(siege, Siege::kQuest, 0) && !quest::bit(siege, Siege::kQuest, 1));
        assert(!d2d::autopilot::sockets_waiting(world, 0) && d2d::autopilot::fate_of(world, *find(voulge)) == ItemFate::keep);
        assert(play(brain, 4000, [&](const auto& decision) { return decision.action != ClientAction::none; }));
        assert(brain.status().objective == "On to the next difficulty");
    }

    // Another he owes nothing for: no walk to him.
    const int spare = give(lead, "vou");
    settle(areas::kHarrogath);
    {
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        assert(play(brain, 6000, [&](const auto& decision) { assert(brain.status().objective != "Larzuk's sockets"); return decision.action != ClientAction::none; }));
    }
    drop(spare);

    // None in the bags: on without.
    drop(voulge);
    quest::set(siege, Siege::kQuest, 0, false);
    quest::set(siege, Siege::kQuest, 1);
    {
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        assert(play(brain, 6000, [&](const auto& decision) { return decision.action != ClientAction::none; }));
        assert(brain.status().objective == "On to the next difficulty");
    }

    // Nightmare, and he still owes it: a polearm found there is picked up and goes back to Normal.
    lead.character.header.difficulty = { 0, 0x80, 0 };
    quest::set(lead.character.header.quests[1], d2d::rules::DenQuest::kQuest, 2);        // the Den's given: nobody to talk to
    settle(areas::kRogueEncampment);
    {
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        assert(!play(brain, 2000, [&](const auto& decision) { return decision.action == ClientAction::previous_difficulty; }));
        settle(areas::kRogueEncampment);
        auto lying = low_polearm;
        lying.ilvl = 38;
        assert(d2d::autopilot::worth_picking(world, lying));
        const int found = give(lead, "vou", 38);
        assert(!d2d::autopilot::worth_picking(world, lying));
        drop(found);
        {
            // Bags full of potions: some make way for it.
            const auto before = lead.character.items;
            d2d::autopilot::Brain third;
            third.set_enabled(true);
            settle(areas::kTowerCellarLevel5);
            d2d::d2s::Item potion;
            potion.code = "mp1";
            const auto room = [&] { return d2d::autopilot::room_in(world, d2d::d2s::item_panel::kInventory, potion).first >= 0; };
            while (room()) give(lead, "mp1");
            world.loot.put({ .code = "vou" }, lead.player.x + 2, lead.player.y, world.level->id, world.fight.spawning.game, now);
            world.loot.ground.back().item = lying;
            const auto held = [&] { return d2d::autopilot::socketing_base(world) >= 0; };
            assert(d2d::autopilot::polearm_wanted(world, world.loot.ground.back().item) && !held());
            int ticks = 0;
            assert(play(third, 1500, [&](const auto&) { ++ticks; world.fight.monsters.clear(); return held(); }));
            std::printf("polearm in the full bags after %d ticks\n", ticks);
            lead.character.items = before;
            settle(areas::kRogueEncampment);
        }
        const int again = give(lead, "vou", 38);
        d2d::autopilot::Brain second;
        second.set_enabled(true);
        assert(play(second, 6000, [&](const auto& decision) { return decision.action == ClientAction::previous_difficulty; }));
        drop(again);
    }

    // Four sockets and a guard: the Countess for the runes, not with them, nor without a guard.
    const int polearm = give(lead, "vou", 40, 4);
    assert(!d2d::autopilot::sockets_waiting(world, 0) && d2d::autopilot::fate_of(world, *find(polearm)) == ItemFate::keep);
    assert(!d2d::autopilot::insight_runes_short(world));
    // A dead mercenary is worth a trip, but not one whose place is the guard's: nobody would bring him back.
    lead.character.header.merc_seed = 77;
    lead.character.header.merc_dead = true;
    const auto goes_home = [&] {
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        settle(areas::kBloodMoor);
        const bool left = play(brain, 50, [&](const auto&) { world.fight.monsters.clear(); return brain.status().objective == "Back to town"; });
        settle(areas::kRogueEncampment);
        return left;
    };
    assert(d2d::autopilot::polearm_lacks_guard(world) && !goes_home());
    const auto with_polearm = lead.character.items;
    drop(polearm);
    assert(goes_home());
    lead.character.items = with_polearm;
    lead.character.header.merc_dead = false;
    for (const auto& row : data->rules.hirelings)
        if (row.version >= 100 && row.difficulty == 2 && d2d::autopilot::guard_with(world, row.id, 40, "Holy Freeze")) lead.character.header.merc_type = std::uint16_t(row.id);
    lead.character.header.merc_seed = 77;
    lead.character.header.merc_exp = 100 * 41 * 40 * 40;
    world.spawn_merc();
    assert(lead.merc && d2d::autopilot::insight_runes_short(world) && d2d::autopilot::sol_sought(world));
    world.set_waypoint(waypoint_index(*data, areas::kBlackMarsh));
    const auto countess = [&] {
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        return play(brain, 3000, [&](const auto&) { return brain.status().objective == "Countess"; });
    };
    // Ral, Tir and Tal are Normal's Countess's; with those it's Nightmare's, for the Sol.
    assert(d2d::autopilot::insight_low_runes_short(world));
    const auto back = [&] {
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        return play(brain, 3000, [&](const auto& decision) { return decision.action == ClientAction::previous_difficulty; });
    };
    assert(!back());                                       // no waypoint to her in Normal: it would come straight back
    const int marsh = waypoint_index(*data, areas::kBlackMarsh);
    lead.character.header.waypoints[0][std::size_t(marsh >> 3)] |= std::uint8_t(1 << (marsh & 7));
    settle(areas::kRogueEncampment);                       // asked in town: a camp in the marsh can hold a bare Sorceress for good
    assert(back() && !countess());
    std::vector<int> lows;
    for (const char* rune : { "r08", "r03", "r07" }) lows.push_back(give(follower, rune));
    assert(!d2d::autopilot::insight_low_runes_short(world) && !back());
    settle(areas::kRogueEncampment);
    assert(countess());
    // She's dead, and what falls a moment later comes along before the new game.
    const auto lay_countess = [&] {
        settle(areas::kTowerCellarLevel5);
        world.fight.monsters.clear();
        auto& fallen = world.fight.monsters.emplace_back();
        using MonType = decltype(data->monsters.types)::value_type;
        const auto kind = std::ranges::find_if(data->monsters.types, [](const MonType& row) { return row.is_att && row.size == 1; });
        assert(kind != data->monsters.types.end());
        fallen.type = int(kind - data->monsters.types.begin());
        fallen.id = 0x7ffff0;
        fallen.mode = "DD";
        fallen.unit.x = lead.player.x + 3;
        fallen.unit.y = lead.player.y;
        fallen.hit_points = 0;
        fallen.super = d2d::rules::TowerQuest::kCountess;
    };
    {
        const auto before = lead.character.items;
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        settle(areas::kRogueEncampment);
        assert(play(brain, 3000, [&](const auto&) { return brain.status().objective == "Countess"; }));
        lay_countess();
        const auto held = [&](const World::Player& hero) { return std::ranges::contains(hero.character.items, "r12", &d2d::d2s::Item::code); };
        int ticks = 0;
        assert(play(brain, 2000, [&](const auto& decision) {
            world.fight.monsters.clear();
            if (++ticks == 20) world.loot.put({ .code = "r12" }, lead.player.x + 3, lead.player.y, world.level->id, world.fight.spawning.game, now);
            assert(decision.action == ClientAction::none);
            return held(lead); }));
        lead.character.items = before;
        settle(areas::kRogueEncampment);
    }
    // Ten games for her at the most, a new one after the last too: then the story goes on.
    {
        const auto before = lead.character, fighter = follower.character;
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        const auto sought = [&](const auto&) { return brain.status().objective == "Countess"; };
        for (int run = 0; run < 10; ++run) {
            assert(play(brain, 3000, sought));
            lay_countess();
            assert(play(brain, 2000, [&](const auto& decision) { world.fight.monsters.resize(1); return decision.action == ClientAction::save_and_restart; }));
            brain.new_game();
            settle(areas::kRogueEncampment);
        }
        assert(!play(brain, 1500, sought));
        lead.character = before;
        follower.character = fighter;
        settle(areas::kRogueEncampment);
    }
    std::erase_if(follower.character.items, [&](const auto& item) { return std::ranges::contains(lows, item.id); });

    // The only Tal is Insight's, though the Fighter's shield has the rest of its Ancients' Pledge; a second goes in it.
    follower.character.stats.values[d2d::d2s::kStr] = 100;
    const auto shield = give(follower, "kit", 40, 3);
    std::vector<int> pledge;
    for (const char* rune : { "r08", "r08", "r09", "r07" }) pledge.push_back(give(follower, rune));
    const auto makes = [&] {
        world.act_as(follower);
        const bool any = !d2d::autopilot::make_word(world).empty();
        world.act_as(lead);
        return any;
    };
    assert(!makes());
    pledge.push_back(give(follower, "r07"));
    assert(makes());
    pledge.push_back(shield);
    std::erase_if(follower.character.items, [&](const auto& item) { return std::ranges::contains(pledge, item.id); });

    // The runs above end before she's worn or sold what she bought: that would fill her bags.
    std::erase_if(lead.character.items, [](const auto& item) { return item.quality == 4 && item.location == d2d::d2s::item_location::kStored; });

    // Three Amn and the gem make the Sol; the casters' Spirits wait. Short of gold they're kept too.
    give(lead, "box");
    lead.character.stats.values[d2d::d2s::kGold] = 100;
    std::vector<int> amns;
    for (int count = 0; count < 3; ++count) amns.push_back(give(count == 0 ? follower : lead, "r11"));
    assert(d2d::autopilot::fate_of(world, *find(amns[1])) != ItemFate::sell && d2d::autopilot::use_cube(world).empty());
    d2d::d2s::Item gem;
    gem.id = ++next_id;
    gem.code = "gcv";
    gem.quality = 2;
    gem.identified = true;
    gem.location = d2d::d2s::item_location::kGround;
    assert(d2d::autopilot::worth_picking(world, gem));
    const int amethyst = give(lead, "gcv");
    assert(!d2d::autopilot::worth_picking(world, gem) && d2d::autopilot::fate_of(world, *find(amethyst)) == ItemFate::keep);
    const auto orders = d2d::autopilot::use_cube(world);
    assert(!orders.empty());
    std::vector<Order> given;
    for (const auto& order : orders) given.push_back({ lead.id, order });
    world.tick(given, now + kTickMs, now);
    world.act_as(lead);
    assert(std::ranges::contains(lead.character.items, "r12", &d2d::d2s::Item::code) && !find(amethyst));
    assert(!d2d::autopilot::sol_sought(world));
    lead.character.stats.values[d2d::d2s::kGold] = 60000;
    for (const char* rune : { "r08", "r03", "r07" }) give(follower, rune);
    assert(!d2d::autopilot::insight_runes_short(world) && !countess());
    assert(std::ranges::any_of(lead.character.merc_items, &d2d::d2s::Item::runeword) && d2d::autopilot::holds_insight(world, lead));
    std::puts("OK: Larzuk's sockets, the Countess and the Cube for Insight");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_insight: %s\n", error.what());
    return 1;
}
