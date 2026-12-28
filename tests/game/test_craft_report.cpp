// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// test-sources: apps/d2d/autopilot/craft_report.cpp
// test-includes: apps/d2d
#include "autopilot/craft_report.hpp"

#include <character_store.hpp>
#include <cube.hpp>
#include <test_data.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdio>
#include <exception>
#include <string>

int main() try {
    using namespace d2d;
    using client::autopilot_ui::scan_crafts;
    namespace grid = d2s::item_panel;
    test::TestData fixture;
    auto& data = fixture.data;
    for (const auto* code : { "rin", "amu", "r01", "r02", "jew", "gpr" }) {
        data.rules.item_base[code];
        data.rules.item_info[code].type = code;
        data.rules.types[code];
    }
    data.rules.item_info["r02"].type = "rune";
    data.rules.types["rune"];
    rules::CubeRecipe rune;
    rune.enabled = true;
    rune.numinputs = 3;
    rune.inputs[0] = { rules::cube_in::kItem, "r01", 0, 0, 3 };
    rune.outputs[0] = { .kind = rules::cube_out::kCode, .code = "r02" };
    rules::CubeRecipe craft;
    craft.enabled = true;
    craft.description = "magic ring + jewel -> sample ring";
    craft.numinputs = 4;
    craft.inputs[0] = { rules::cube_in::kItem, "rin", 0, 4 };
    craft.inputs[1] = { rules::cube_in::kItem, "r01" };
    craft.inputs[2] = { rules::cube_in::kItem, "jew" };
    craft.inputs[3] = { rules::cube_in::kItem, "gpr" };
    craft.outputs[0] = { .kind = rules::cube_out::kUseType, .quality = 8 };
    data.cube_recipes = { rune, craft };
    auto locked = craft;
    locked.min_diff = 2;
    data.cube_recipes.push_back(locked);
    locked.min_diff = 0;
    locked.enabled = false;
    data.cube_recipes.push_back(locked);
    game::World world(&data, -1, -1);
    game::CharacterStore store;
    world.characters = &store;
    auto& stash = world.shared_stash.emplace();
    const auto make = [](const std::string& code, int quality = 2, int panel = grid::kInventory) {
        d2s::Item item;
        item.code = code;
        item.identified = true;
        item.quality = quality;
        item.panel = panel;
        return item;
    };
    auto& leader = world.lead().character;
    leader.name = "Vex";
    leader.items.push_back(make("box"));
    leader.items.push_back(make("rin", 4, grid::kStash));
    auto& follower = world.add_player().character;
    follower.name = "Nox";
    follower.items.push_back(make("jew", 4, grid::kCube));
    stash.tabs.front().items.push_back(make("gpr"));
    stash.materials["r01"].assign(2, make("r01"));
    const auto report = scan_crafts(world);
    assert(report.cube && report.shared && report.options.size() == 2 && report.ready == 1);
    const auto& ready = report.options.front();
    assert(ready.verified && ready.name == "Sample ring");
    assert(ready.parts[0].source.starts_with("Vex / Stash") && ready.parts[1].source == "Materials");
    assert(ready.parts[2].source.starts_with("Nox / Cube") && ready.parts[3].source.starts_with("Shared tab 1"));
    assert(report.options.back().missing == 1 && report.options.back().parts.front().have == 2);
    assert(stash.materials.at("r01").size() == 2 && leader.items.size() == 2 && follower.items.size() == 1);
    stash.materials["r01"].push_back(make("r01"));
    assert(scan_crafts(world).ready == 2); // Alternative uses of the same stock.
    leader.items.back().uid = 123;
    world.by_hand.gear.insert(123);
    assert(scan_crafts(world).ready == 1);
    world.by_hand.gear.clear();
    leader.items.back().props.push_back({ .stat = d2s::kMagicFind, .value = 20 });
    assert(scan_crafts(world).ready == 1);
    leader.items.back().props.clear();
    leader.items.back().identified = false;
    assert(scan_crafts(world).ready == 1);
    leader.items.back().identified = true;
    leader.items.back().location = d2s::item_location::kEquipped;
    assert(scan_crafts(world).ready == 1);
    world.characters = nullptr;
    assert(!scan_crafts(world).shared && scan_crafts(world).ready == 0);
    world.characters = &store;
    auto shadow = rune;
    shadow.outputs[0].code = "other";
    data.cube_recipes.insert(data.cube_recipes.begin(), shadow);
    assert(scan_crafts(world).ready == 0); // Earlier row wins the same ingredients.
    rules::CubeRecipe jewelry;
    jewelry.enabled = true;
    jewelry.numinputs = 3;
    jewelry.inputs[0] = { rules::cube_in::kType, "rin", 0, 4, 3 };
    jewelry.outputs[0] = { .kind = rules::cube_out::kCode, .code = "amu", .quality = 4 };
    data.cube_recipes = { jewelry };
    stash.tabs.front().items.push_back(make("rin", 4));
    follower.items.push_back(make("rin", 4));
    assert(scan_crafts(world).options.front().missing == 1);
    leader.items.push_back(make("rin", 4));
    assert(scan_crafts(world).ready == 1);
    data.cube_recipes.front().cls = 2;
    leader.header.cls = 1;
    assert(scan_crafts(world).options.empty());
    // Repeated runes use distinct copies. Only matching, empty, unprotected bases qualify.
    auto& tables = data.rules;
    tables.types["rune"].equiv[0] = "sock";
    tables.types["sock"];
    tables.item_info["r01"].type = "rune";
    tables.item_info["cap"].type = "helm";
    tables.item_info["cap"].kind = 1;
    tables.item_base["cap"];
    tables.types["helm"].body[0] = d2s::body_location::kHead;
    rules::Tables::Runeword word;
    word.name = "Sample";
    word.complete = true;
    word.itypes = { "helm" };
    word.runes = { "r01", "r02", "r01" };
    tables.runewords.push_back(word);
    word.name = "Excluded";
    word.etypes = { "helm" };
    tables.runewords.push_back(word);
    word.ladder = true;
    word.name = "Ladder";
    word.etypes.clear();
    word.runes = { "r02", "r01", "r01" };
    tables.runewords.push_back(word);
    leader.expansion = true;
    leader.stats.values[d2s::kLevel] = 50;
    for (auto* hero : { &leader, &follower }) {
        hero->stats.values[d2s::kStr] = 40;
        hero->stats.values[d2s::kDex] = 40;
    }
    follower.stats.values[d2s::kLevel] = 1;
    tables.item_info["cap"].req_lvl = 10;
    auto helm = make("cap");
    helm.uid = 991;
    helm.socketed = true;
    helm.sockets = 3;
    helm.defense = 100;
    stash.tabs.front().items.push_back(helm);
    stash.materials["r01"].resize(1);
    follower.items.push_back(make("r02"));
    const auto shortfall = scan_crafts(world, true);
    assert(shortfall.options.size() == 2 && !shortfall.ready);
    const auto& sample = shortfall.options.front();
    assert(sample.name == "Sample" && sample.missing == 1 && sample.bases.size() == 1);
    assert(sample.parts[0].have == 1 && sample.parts[1].source.starts_with("Nox") && sample.parts[2].have == 0);
    assert(sample.bases[0].heroes.starts_with("Vex +") && !sample.bases[0].heroes.contains("Nox"));
    assert(shortfall.options.back().bases.empty() && shortfall.options.back().types == "3 sockets, helm, no helm");
    stash.materials["r01"].push_back(make("r01"));
    const auto ready_words = scan_crafts(world, true);
    assert(ready_words.ready == 1 && ready_words.options.front().verified);
    assert(stash.tabs.front().items.back().socketed_items.empty() && !stash.tabs.front().items.back().runeword);
    assert(!stash.tabs.front().items.back().seed_kept && stash.materials.at("r01").size() == 2);
    tables.ladder_runewords = true;
    assert(scan_crafts(world, true).ready == 2);
    world.by_hand.gear.insert(991);
    assert(scan_crafts(world, true).ready == 0);
    world.by_hand.gear.clear();
    auto& stored = stash.tabs.front().items.back();
    stored.quality = 4;
    assert(scan_crafts(world, true).ready == 0);
    stored.quality = 3;
    stored.sockets = 2;
    assert(scan_crafts(world, true).ready == 0);
    stored.sockets = 3;
    stored.socketed_items.push_back(make("r01"));
    assert(scan_crafts(world, true).ready == 0);
    leader.expansion = false;
    assert(scan_crafts(world, true).options.empty());
    std::puts("test_craft_report: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
