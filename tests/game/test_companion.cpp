// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// Paladin companion in the World: hire, gear, pickup, skills, revive, sidecar; the save's own
// hireling and his gear stay as they were. Made-up rows (test_data.hpp); no game data.

#include <character_store.hpp>
#include <companion.hpp>
#include <companion/companion.hpp>
#include <d2s.hpp>
#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <hire.hpp>
#include <level.hpp>
#include <protocol.hpp>
#include <rules.hpp>
#include <test_data.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace d2d::game;
namespace body = d2d::d2s::body_location;

namespace {

d2d::d2s::Item made(const char* code) {
    d2d::d2s::Item item;
    item.code = code;
    item.identified = true;
    item.quality = 2;
    return item;
}

void rows(d2d::test::TestData& test) {
    auto& rules = test.data.rules;
    rules.item_info["cap"] = { .width = 2, .height = 2, .type = "helm", .kind = 1 };
    rules.item_info["ssd"] = { .width = 1, .height = 3, .type = "swor", .kind = 2 };
    rules.types["helm"] = { .body = { body::kHead, body::kHead } };
    rules.types["swor"] = { .body = { body::kRightArm, body::kLeftArm } };
    auto& skills = rules.class_skills[d2d::rules::kPaladinClass];
    skills.resize(3);
    for (auto& skill : skills) skill = { .name = "made up", .page = 1, .req_level = 1, .max_level = 20, .in_game = true };
    test.skill(96, "Sacrifice");
    test.skill(98, "Might").aura = true;
    test.monster(338, "act2hire");
    GameData::Merc guard;
    guard.npc.id = "act2hire";
    guard.npc.velocity = 6;
    test.data.mercs[6] = guard;
}

bool wears(const Fight::Hero& hero, const std::string& code) {
    return std::ranges::any_of(hero.character.merc_items, [&](const auto& item) { return item.code == code; });
}

d2d::rules::Trade last_trade(const World::Player& hero) {
    for (auto event = hero.events.rbegin(); event != hero.events.rend(); ++event)
        if (const auto* trade = std::get_if<ev::TradeResult>(&*event)) return trade->result;
    return d2d::rules::Trade::refused;
}

void lie(World& world, d2d::d2s::Item item, bool put_down) {
    Loot::GroundItem lying;
    lying.item = std::move(item);
    lying.x = world.actor->merc->unit.x;
    lying.y = world.actor->merc->unit.y;
    lying.put_down = put_down;
    world.loot.ground.push_back(std::move(lying));
}

}  // namespace

int main() try {
    d2d::test::TestData test;
    rows(test);
    Level open;
    open.id = 2;                                                // out of town
    open.ds1 = d2d::ds1::Map(16, 16, 1, 1);
    open.walk.assign(80 * 80, 0);
    open.npcs.push_back({});
    open.npcs.back().hc_idx = d2d::rules::kMercNpcs[0];
    World world(&test.data, -1, -1);
    world.level = &open;
    world.fight.enter(&open);
    world.loot.ground_level = &open;
    assert(!world.paladin_companion);                           // archived: only who asks for him
    world.paladin_companion = true;
    auto& hero = *world.actor;
    hero.character.name = "Tester";
    hero.character.stats.values[d2d::d2s::kLevel] = 3;
    hero.character.stats.values[d2d::d2s::kGold] = 10000;
    hero.player.x = hero.player.y = 8.5f;

    // A classic game has no hirelings' gear, no expansion list: no Paladin.
    hero.character.expansion = false;
    assert(!companion_for_hire(world) && !companion_hire(world));
    hero.character.expansion = true;
    world.paladin_companion = false;
    assert(world.hire_offers(0).empty());
    world.paladin_companion = true;

    // The client can offer a companion before Kashya opens her regular roster.
    const auto early = world.view().hire_offers;
    assert(!early.empty() && early.front().id == d2d::rules::kPaladinOfferId && early.front().name == d2d::rules::kPaladinHireName);

    // The save's own hireling steps aside with his gear, untouched.
    hero.character.header.merc_seed = 77;
    hero.character.header.merc_type = 6;
    auto spear = made("ssd");
    spear.location = d2d::d2s::item_location::kEquipped;
    spear.slot = body::kRightArm;
    hero.character.merc_items = { spear };
    const auto offers = world.hire_offers(0);
    assert(!offers.empty() && offers.front().id == d2d::rules::kPaladinOfferId && world.stock_hire_offers(0).size() + 1 == offers.size());
    world.apply(cmd::Hire{ d2d::rules::kPaladinHireName }, 1000);
    assert(hero.companion.hired && hero.companion_unit && hero.merc && hero.merc_npc == hero.companion_npc.get());
    assert(hero.merc_npc->player_class == d2d::rules::kPaladinClass);
    assert(hero.character.header.merc_seed == 77 && hero.character.merc_items.empty() && hero.stock_merc_items.size() == 1);
    assert(world.hire_offers(0).empty());
    assert(world.view().companion && world.view().merc_sheet);

    // His gear, from the hand and back; his backpack.
    hero.held = made("cap");
    world.apply(cmd::MercItem{ body::kHead }, 1040);
    assert(!hero.held && wears(hero, "cap") && hero.companion.items.empty());
    assert(world.view().companion->companion.items.size() == 1);
    world.apply(cmd::MercItem{ body::kHead }, 1080);
    assert(hero.held && !wears(hero, "cap"));
    world.apply(cmd::CompanionBag{ 1, 1 }, 1120);
    assert(!hero.held && hero.companion.items.size() == 1);
    world.apply(cmd::CompanionBag{ 2, 2 }, 1160);               // its far cell
    assert(hero.held && hero.companion.items.empty());
    world.apply(cmd::MercItem{ 0 }, 1200);
    assert(!hero.held && wears(hero, "cap"));

    // What drops near him he takes; what a player put down, or what just fell, he leaves.
    lie(world, made("ssd"), true);
    companion_turn(world, 5000);
    assert(world.loot.ground.size() == 1);
    world.loot.ground.clear();
    lie(world, made("ssd"), false);
    companion_turn(world, 500);
    assert(world.loot.ground.size() == 1);
    open.id = 1;
    companion_turn(world, 5000);                                // in town
    assert(world.loot.ground.size() == 1);
    open.id = 2;
    companion_turn(world, 5000);
    assert(world.loot.ground.empty() && wears(hero, "ssd"));

    // Skills: the first of each kind is used at once; the server knows which is an aura.
    hero.companion.skill_points = 2;
    world.apply(cmd::CompanionSkill{ 0 }, 5040);
    world.apply(cmd::CompanionSkill{ 2 }, 5080);
    assert(hero.companion.pinned_skill == 96 && hero.companion.pinned_aura == 98 && hero.merc_aura == 98);
    world.apply(cmd::CompanionPin{ 98 }, 5120);
    assert(hero.companion.pinned_aura == -1 && hero.companion.pinned_skill == 96 && hero.merc_aura == -1);

    // The sidecar: him as he was, wounded.
    const auto dir = std::filesystem::temp_directory_path() / "d2d-companion-test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    CharacterStore store{ dir, nullptr };
    world.characters = &store;
    hero.merc->hit_points = 9;
    auto why = companion_store(world);
    assert(why.empty());
    const auto reload = [&] {                                   // as a save just loaded: its own hireling's gear on
        hero.character.merc_items = { spear };
        companion_load(world);
        world.spawn_merc(true);
    };
    reload();
    assert(hero.companion_unit && hero.merc && hero.merc->hit_points == 9 && wears(hero, "cap") && wears(hero, "ssd"));
    assert(hero.companion.skills[0] == 1 && hero.stock_merc_items.size() == 1 && hero.companion.items.empty());

    hero.character.expansion = false;
    companion_load(world);
    assert(!hero.companion.hired && !companion_for_hire(world));
    hero.character.expansion = true;
    reload();

    // Dead: saved dead, never the save's hireling instead, and back only for gold.
    hero.merc->hit_points = 0;
    why = companion_store(world);
    assert(why.empty());
    reload();
    assert(hero.companion.dead && !hero.companion_unit && !hero.merc && world.view().companion->companion.dead);
    assert(!companion_hire(world) && world.hire_offers(0).empty());
    world.apply(cmd::CompanionPin{ 96 }, 5900);
    assert(hero.companion.pinned_skill == 96);
    const auto cost = d2d::rules::companion_resurrect_cost(hero.companion.level);
    auto& gold = hero.character.stats.values[d2d::d2s::kGold];
    gold = cost - 1;
    world.apply(cmd::ResurrectMerc{ 0 }, 6000);
    assert(last_trade(hero) == d2d::rules::Trade::no_gold && hero.companion.dead && gold == cost - 1);
    gold = cost + 5;
    world.apply(cmd::ResurrectMerc{ 0 }, 6040);
    assert(last_trade(hero) == d2d::rules::Trade::hireling && !hero.companion.dead && hero.merc && hero.companion_unit && gold == 5);
    assert(hero.merc->hit_points == world.fight.merc_max_life());

    // A file that can't be read is kept beside the new one.
    const auto file = d2d::rules::companion_path(dir, "Tester");
    std::ofstream(file) << "junk";
    reload();
    const auto backup = file.string() + ".bak";
    assert(!hero.companion.hired && std::filesystem::exists(backup) && companion_for_hire(world));
    reload();
    assert(!std::filesystem::exists(backup + ".1") && companion_for_hire(world));
    std::ofstream(file) << "truncated";
    reload();
    std::string first, second;
    std::ifstream(backup) >> first;
    std::ifstream(backup + ".1") >> second;
    assert(first == "junk" && second == "truncated" && companion_for_hire(world));

    // A blocked backup path must leave the damaged original safe from a new hire.
    std::filesystem::create_directory(backup + ".2");
    std::ofstream(file) << "damaged";
    reload();
    const bool replaced = companion_hire(world);
    assert(!replaced && !companion_for_hire(world));
    std::string original;
    std::ifstream(file) >> original;
    assert(original == "damaged");
    std::filesystem::remove(file);
    reload();
    assert(companion_for_hire(world));
    std::filesystem::remove_all(dir);

    std::printf("OK: Paladin companion hire, gear, pickup, skills, revive and sidecar in the World\n");
    return 0;
} catch (const std::exception& error) {
    std::printf("test_companion: %s\n", error.what());
    return 1;
}
