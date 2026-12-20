// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// Paladin companion in the World: hire, spawn, gear, pickup, skills, death/revive, sidecar.
// Made-up rows (test_data.hpp); no game data.

#include <character_store.hpp>
#include <companion.hpp>
#include <companion/companion.hpp>
#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <level.hpp>
#include <protocol.hpp>
#include <rules.hpp>
#include <test_data.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <string>

using namespace d2d::game;

int main() try {
    d2d::test::TestData test;
    test.data.rules.item_info["cap"] = { .width = 2, .height = 2, .type = "helm", .kind = 1 };
    test.data.rules.item_info["ssd"] = { .width = 1, .height = 3, .type = "swor", .kind = 2 };
    test.data.rules.types["helm"] = { .body = { d2d::d2s::body_location::kHead, 0 } };
    test.data.rules.types["swor"] = { .body = { d2d::d2s::body_location::kRightArm, 0 } };
    test.data.rules.class_skills[d2d::rules::kPaladinClass].resize(3);
    test.data.rules.class_skills[d2d::rules::kPaladinClass][0] = { .name = "Sacrifice", .page = 1, .req_level = 1, .max_level = 20, .in_game = true };
    test.data.rules.class_skills[d2d::rules::kPaladinClass][1] = { .name = "Smite", .page = 1, .req_level = 1, .max_level = 20, .in_game = true };
    test.data.rules.class_skills[d2d::rules::kPaladinClass][2] = { .name = "Might", .page = 2, .req_level = 1, .max_level = 20, .in_game = true };

    Level open;
    open.ds1 = d2d::ds1::Map(16, 16, 1, 1);
    open.walk.assign(80 * 80, 0);
    World world(&test.data, -1, -1);
    world.level = &open;
    world.fight.enter(&open);
    world.paladin_companion = true;
    auto& hero = *world.actor;
    hero.character.name = "Tester";
    hero.character.expansion = true;
    hero.character.stats.values[d2d::d2s::kLevel] = 3;
    hero.character.stats.values[d2d::d2s::kGold] = 10000;
    hero.player.x = 8.5f;
    hero.player.y = 8.5f;

    const auto offers_before = world.hire_offers(0);
    assert(!offers_before.empty() && offers_before.front().id == d2d::rules::kPaladinOfferId);

    world.apply(cmd::Hire{ d2d::rules::kPaladinHireName }, 1000);
    assert(hero.companion.hired && hero.companion_unit && hero.merc && hero.merc_npc);
    assert(hero.merc->npc.id == "paladin");
    const auto view = world.view();
    assert(view.companion && view.merc && view.merc->paladin && view.merc_sheet);

    hero.held = d2d::d2s::Item{ .code = "cap", .identified = true };
    world.apply(cmd::MercItem{ d2d::d2s::body_location::kHead }, 1040);
    assert(!hero.held);
    bool wearing = false;
    for (const auto& item : hero.companion.items)
        if (item.slot == d2d::d2s::body_location::kHead) wearing = true;
    assert(wearing);

    Loot::GroundItem lying;
    lying.item = { .code = "ssd", .identified = true };
    lying.x = hero.merc->unit.x;
    lying.y = hero.merc->unit.y;
    world.loot.ground_level = &open;
    world.loot.ground.push_back(std::move(lying));
    companion_turn(world, 1080);
    bool sword = false;
    for (const auto& item : hero.companion.items) if (item.code == "ssd") sword = true;
    assert(sword && world.loot.ground.empty());

    hero.companion.skill_points = 2;
    world.apply(cmd::CompanionSkill{ 0 }, 1120);
    world.apply(cmd::CompanionSkill{ 2 }, 1160);
    world.apply(cmd::CompanionPin{ d2d::rules::kPaladinSkillIds[2], true }, 1200);
    assert(hero.companion.skills[0] == 1 && hero.companion.pinned_aura == d2d::rules::kPaladinSkillIds[2]);

    Monster foe;
    foe.id = 9;
    foe.hit_points = 4;
    foe.stats.hit_points = 4;
    foe.unit.x = hero.merc->unit.x;
    foe.unit.y = hero.merc->unit.y;
    world.fight.monsters.push_back(std::move(foe));
    companion_turn(world, 1240);
    assert(!world.fight.monsters.empty() && world.fight.monsters[0].hit_points < 4);

    hero.merc->hit_points = 0;
    companion_turn(world, 1280);
    assert(hero.companion.dead && !hero.merc);

    open.npcs.push_back({});
    open.npcs.back().hc_idx = d2d::rules::kMercNpcs[0];
    assert(companion_resurrect(world, 0));
    assert(!hero.companion.dead && hero.merc && hero.companion_unit);

    const auto dir = std::filesystem::temp_directory_path() / "d2d-companion-test";
    std::filesystem::create_directories(dir);
    CharacterStore store{ dir, nullptr };
    world.characters = &store;
    companion_store(world);
    hero.companion = {};
    companion_load(world);
    assert(hero.companion.hired && hero.companion.skills[0] == 1);
    std::filesystem::remove_all(dir);

    std::printf("OK: Paladin companion hire, spawn, gear, pickup, skills, revive and sidecar\n");
    return 0;
} catch (const std::exception& error) {
    std::printf("test_companion: %s\n", error.what());
    return 1;
}
