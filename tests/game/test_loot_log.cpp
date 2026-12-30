// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game autopilot
// test-sources: apps/d2d/autopilot/loot_log.cpp apps/d2d/autopilot/recap.cpp
// test-includes: apps/d2d
// The autopilot's Loot tab list (apps/d2d/autopilot/loot_log.cpp): what goes on it, once each, and where a
// find is as it's worn, handed over, socketed or sold. Made-up rows (test_data.hpp); no game data.
#include "autopilot/loot_log.hpp"

#include <d2s.hpp>
#include <d2s_items.hpp>
#include <level.hpp>
#include <test_data.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

using namespace d2d::game;
using d2d::client::LootLog;
using d2d::client::autopilot_ui::LootKind;
namespace location = d2d::d2s::item_location;

namespace {

d2d::d2s::Item made(const char* code, int quality, std::uint32_t uid) {
    d2d::d2s::Item item;
    item.code = code;
    item.quality = quality;
    item.uid = uid;
    item.identified = quality <= 3;
    return item;
}

void rows(d2d::test::TestData& test) {
    auto& rules = test.data.rules;
    rules.item_info["rin"] = { .width = 1, .height = 1, .type = "ring" };
    rules.item_info["cap"] = { .width = 2, .height = 2, .type = "helm", .kind = 1 };
    rules.item_info["r07"] = { .width = 1, .height = 1, .type = "rune" };
    rules.item_info["gcv"] = { .width = 1, .height = 1, .type = "gem" };
    rules.item_info["cm1"] = { .width = 1, .height = 1, .type = "char" };
    rules.item_info["leg"] = { .width = 1, .height = 2, .type = "helm" };
    rules.item_base["leg"].quest = 1;
    for (const char* type : { "helm", "rune", "gem", "char", "ring" }) rules.types[type] = {};
}

void take(World& world, d2d::d2s::Item item, bool put_down = false) {
    Loot::GroundItem lying;
    lying.item = std::move(item);
    lying.put_down = put_down;
    world.loot.number(lying);
    world.loot.ground.push_back(std::move(lying));
    world.loot.take(world.loot.ground.size() - 1, 1000);
}

void take_gold(World& world, int gold, int owner) {
    Loot::GroundItem lying;
    lying.item.code = "gld";
    lying.gold = gold;
    lying.owner = owner;
    world.loot.ground.push_back(std::move(lying));
    world.loot.take(world.loot.ground.size() - 1, 1000);
}

}  // namespace

int main() try {
    d2d::test::TestData test;
    rows(test);
    test.data.inv_layout[0].cols = 10;
    test.data.inv_layout[0].rows = 8;
    Level open;
    open.id = 2;
    open.name = "Blood Moor";
    open.ds1 = d2d::ds1::Map(16, 16, 1, 1);
    open.walk.assign(80 * 80, 0);
    World world(&test.data, -1, -1);
    world.level = &open;
    world.loot.ground_level = &open;
    auto& lead = *world.actor;
    lead.character.name = "Lyra";
    lead.character.character_class = 0;
    lead.character.stats.values[d2d::d2s::kLevel] = 30;

    LootLog log;
    log.enter(world, "Lyra");

    // The good finds are listed, each under its kind; plain, magic and quest items aren't.
    take(world, made("cap", 7, 11));
    take(world, made("cap", 6, 12));
    take(world, made("r07", 2, 13));
    take(world, made("gcv", 2, 14));
    take(world, made("cm1", 4, 15));
    take(world, made("cap", 2, 16));
    take(world, made("cap", 4, 17));
    take(world, made("leg", 7, 18));
    assert(log.rows().size() == 5);
    assert(log.rows()[0].kind == LootKind::unique && log.rows()[0].finder == "Lyra" && log.rows()[0].area == "Blood Moor");
    assert(log.rows()[2].kind == LootKind::rune && log.rows()[4].kind == LootKind::charm);
    assert(log.counts()[std::size_t(LootKind::rare)] == 1 && log.counts()[std::size_t(LootKind::set)] == 0);
    log.look(world);
    assert(log.rows()[0].now == "Bags");
    // Another item with the rune's seed isn't the rune: seeds repeat from game to game.
    auto same_seed = made("cap", 2, 13);
    same_seed.id = 500;
    same_seed.location = location::kEquipped;
    lead.character.items.push_back(same_seed);
    log.look(world);
    assert(log.rows()[2].now == "Bags");
    std::erase_if(lead.character.items, [](const auto& item) { return item.id == 500; });

    // Gold off a monster counts; a pile another hero put down doesn't.
    take_gold(world, 250, 0);
    take_gold(world, 400, 2);
    assert(log.gold() == 250);

    // Worn, stashed, a rune into its socket, sold.
    auto& items = lead.character.items;
    const auto carried = [&](std::uint32_t uid) {
        const auto found = std::ranges::find(items, uid, &d2d::d2s::Item::uid);
        assert(found != items.end());
        return found;
    };
    carried(11)->location = location::kEquipped;
    carried(14)->panel = d2d::d2s::item_panel::kStash;
    carried(16)->socketed_items.push_back(*carried(13));
    items.erase(carried(13));
    items.erase(carried(12));
    log.look(world);
    assert(log.rows()[0].now == "Worn" && log.rows()[3].now == "Stash" && log.rows()[2].now == "Socketed" && log.rows()[1].now == "Sold or used");

    // Handed to another hero by the floor: the same find, and theirs now.
    auto handed = *carried(11);
    items.erase(carried(11));
    handed.location = location::kStored;
    auto& other = world.add_player();
    other.character.name = "Kira";
    other.character.stats.values[d2d::d2s::kLevel] = 30;
    world.act_as(other);
    take(world, std::move(handed), true);
    log.look(world);
    assert(log.rows().size() == 5 && log.rows()[0].finder == "Lyra" && log.rows()[0].now == "Bags, Kira");

    // Benched, she keeps it: the row stays as it was.
    world.act_as(lead);
    std::erase_if(world.players, [&](const auto& player) { return player->character.name == "Kira"; });
    log.look(world);
    assert(log.rows()[0].now == "Bags, Kira");

    // The same character's next game goes on with the list. Unit ids start over there, so the gem is met by its
    // seed and code; a find with a seed that came before is a new find.
    log.enter(world, "Lyra");
    items.insert(items.begin(), made("gcv", 2, 0));             // one that was never found, in the bags
    items.front().panel = d2d::d2s::item_panel::kInventory;
    int fresh_id = 1;
    for (auto& item : items) {
        item.id = fresh_id++;
        for (auto& inside : item.socketed_items) { inside.id = -1; inside.uid = 0; }
        if (item.code == "gcv") item.uid = 0;                  // a save keeps no seed of a gem's or a rune's
    }
    world.loot.next_id = fresh_id;
    log.look(world);
    assert(log.rows().size() == 5 && log.gold() == 250 && log.rows()[3].now == "Stash" && log.rows()[4].now == "Bags");
    assert(log.rows()[2].now == "Socketed");
    take(world, made("r07", 2, 13));
    log.look(world);
    assert(log.rows().size() == 6 && log.rows()[5].now == "Bags" && log.counts()[std::size_t(LootKind::rune)] == 2);
    std::erase_if(items, [](const auto& item) { return item.code == "gcv"; });
    log.look(world);
    assert(log.rows()[3].now == "Sold or used" && log.rows()[4].now == "Bags");

    d2d::autopilot::Status status;
    status.enabled = true;
    log.statistics.begin(status, 0, 0);
    take(world, made("rin", 6, 19));
    log.statistics.finish(status, 0, 40);
    assert(!log.rows().back().name.starts_with("["));
    const auto ring = std::ranges::find(items, "rin", &d2d::d2s::Item::code);
    assert(ring != items.end());
    ring->props.push_back(d2d::d2s::ItemProp{ d2d::d2s::kStr, 0, 12 });
    ring->identified = true;
    log.look(world);
    assert(log.rows().back().name.starts_with("[0.5/6] "));
    log.look(world);
    assert(log.statistics.session().rings == 1 && log.statistics.finders().at("Lyra").finds == 1);

    // Another character starts a list of its own.
    log.enter(world, "Galen");
    assert(log.rows().empty() && log.gold() == 0);

    // A separate history across leaders, with delayed identification and two copies of one unique.
    auto& tables = test.data.rules;
    tables.item_base["cap"].quest = 0;
    tables.uniques.push_back({ .code = "cap", .index = "Bright Cap" });
    tables.sets.push_back({ .code = "cap", .index = "Dark Cap" });
    const auto folder = std::filesystem::temp_directory_path() /
                        ("d2d-grail-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!std::filesystem::create_directory(folder)) return 1;
    const auto history = folder / "stats.cfg";
    lead.character.header.status = 0;
    LootLog journal;
    journal.enter(world, "Lyra", history);
    assert(journal.collection.size() == 2 && journal.grail_persistent());
    d2d::autopilot::Status route_status;
    route_status.enabled = true;
    route_status.paused = false;
    route_status.mode = d2d::autopilot::Mode::farming;
    route_status.farm_target = "chaosbaal";
    journal.recap.begin(journal.statistics.session(), open.name, 0, 1);
    journal.statistics.begin(route_status, 0, 0);
    auto unique = made("cap", 7, 301);
    unique.unique_id = 0;
    unique.ethereal = true;
    take(world, std::move(unique));
    assert(!journal.collection.front().copies);
    // Only the same item actually leaving the leader's bag for a body slot counts.
    journal.recap.commentary.toggle();
    d2d::autopilot::Decision change;
    change.commands.emplace_back(cmd::EquipFromBag{ carried(301)->id });
    journal.watch_decision(world, change);
    journal.follow(world);
    assert(journal.recap.commentary.caption(0).empty());
    journal.watch_decision(world, change);
    carried(301)->location = location::kEquipped;
    journal.follow(world);
    assert(journal.recap.commentary.caption(0).starts_with("Equipped "));
    carried(301)->location = location::kStored;
    journal.statistics.finish(route_status, 0, 40);
    assert(journal.recap.visible() == 1 && journal.recap.events().front().area == "Blood Moor");
    carried(301)->identified = true;
    open.name = "Town";
    journal.look(world);
    journal.look(world);
    assert(journal.collection.front().copies == 1 && journal.collection.front().ethereal == 1);
    assert(journal.collection.front().first.area == "Blood Moor");
    auto second = made("cap", 7, 302);
    second.unique_id = 0;
    second.identified = true;
    take(world, std::move(second));
    auto member = made("cap", 5, 303);
    member.set_id = 0;
    member.identified = true;
    take(world, std::move(member));
    assert(journal.recap.visible() == 1);   // manual finds stay in Loot
    journal.enter(world, "Galen", history);
    assert(journal.recap.visible() == 0);
    assert(!journal.grail_warning && journal.collection.front().copies == 2 && journal.collection.back().copies == 1);
    assert(journal.collection.front().first.leader == "Lyra" && journal.collection.front().first.target == "0.chaosbaal");
    assert(journal.collection.back().first.target.empty());
    assert(journal.collection.front().first_ethereal.hero == "Lyra" && journal.collection.front().ethereal == 1);
    assert(journal.collection.front().first.area == "Blood Moor" && journal.collection.back().first.area == "Town");
    // Reusing a name in another mode must never mix histories.
    lead.character.header.status |= 0x04;
    journal.enter(world, "Galen", history);
    assert(journal.collection.front().copies == 0);

    // Only identified, matching stash items count. No attribution to this game or hero.
    auto& stash = world.shared_stash.emplace();
    stash.kind = { .hardcore = true, .expansion = false };
    stash.tabs.resize(2);
    stash.tabs.front().items.push_back(*carried(301)); // ethereal
    stash.grail.push_back(*carried(303));              // set
    auto personal = *carried(302);
    personal.panel = d2d::d2s::item_panel::kStash;
    personal.location = d2d::d2s::item_location::kStored;
    items.push_back(std::move(personal));
    auto hidden = *carried(302);
    hidden.identified = false;
    stash.tabs.back().items.push_back(std::move(hidden));
    auto wrong = *carried(302);
    wrong.code = "rin";
    stash.tabs.back().items.push_back(std::move(wrong));
    journal.import_stash(world);
    assert(journal.collection.front().copies == 2 && journal.collection.front().ethereal == 1);
    assert(journal.collection.back().copies == 1 && journal.collection.back().first.hero.empty());
    assert(journal.collection.back().first.area == "Stash" && journal.rows().empty());
    assert(journal.statistics.session().uniques == 0 && journal.statistics.session().sets == 0);
    const auto file = folder / "grail-classic-hc.log";
    const auto size = std::filesystem::file_size(file);
    stash.tabs.front().items.swap(stash.tabs.back().items);
    journal.import_stash(world);
    assert(std::filesystem::file_size(file) == size);
    stash.tabs.back().items.push_back(*carried(301));
    journal.import_stash(world);
    assert(journal.collection.front().copies == 3 && journal.collection.front().ethereal == 2);
    stash.tabs.clear();
    stash.grail.clear();
    journal.enter(world, "Lyra", history);
    journal.import_stash(world);
    assert(!journal.grail_warning && journal.collection.front().copies == 3 && journal.collection.back().copies == 1);
    stash.grail.push_back(*carried(301));
    stash.grail.push_back(*carried(301));
    lead.character.header.status = 0;
    journal.enter(world, "Lyra", history);
    journal.import_stash(world);
    assert(journal.collection.front().copies == 2 && journal.collection.front().first.hero == "Lyra");
    {
        std::ofstream broken(folder / "grail-classic-sc.log", std::ios::app);
        broken << "incomplete record";
    }
    journal.enter(world, "Galen", history);
    assert(journal.grail_warning && journal.collection.front().copies == 2);
    std::filesystem::remove_all(folder);

    // The career journal: each hero's own part of a pile, and what a full purse left over from a sale is still a sale's.
    Character partner;
    partner.name = "Nox";
    partner.stats.values[d2d::d2s::kLevel] = 30;
    std::vector<std::string> noted;
    world.loot.on_career = [&](const Character& who, int area, const Loot::CareerEvent& event) {
        noted.push_back(who.name + " " + std::to_string(area) + " " + std::string(event.kind) + " " + std::to_string(event.amount));
    };
    world.loot.gold_sharers = [&] { return std::vector<Character*>{ &partner }; };
    take_gold(world, 100, 0);
    take_gold(world, 400, 2);
    assert((noted == std::vector<std::string>{ "Nox 2 drop 50", "Lyra 2 drop 50" }));
    world.loot.gold_sharers = {};
    world.loot.ground.push_back({ .gold = 70, .sale = true });
    world.loot.ground.back().item.code = "gld";
    world.loot.take(world.loot.ground.size() - 1, 1000);
    assert(noted.size() == 3 && noted.back() == "Lyra 2 sale 70");
    world.loot.on_career = {};
    std::puts("test_loot_log: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
