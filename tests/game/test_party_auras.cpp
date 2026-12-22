// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// What a hero gives its party, on the 1.14d rows: a Paladin's Salvation and Concentration and a Druid's Oak Sage
// (do 65, FUN_005cf010 -> FUN_0056b7e0: every ally in range), a Paladin's Conviction on a monster whoever strikes it
// (do 66, FUN_005cf3a0), a Barbarian's Battle Orders as its nova reaches them (hit 18, FUN_005ab0b0). None of it to a
// player outside the party (FUN_00554de0), out of range, or from a dead hero.

#include <character.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <fight.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <missile_flight.hpp>
#include <skills.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int kSeed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, kSeed);
    assert(data);
    if (!data->patched) return D2D_TEST_SKIPPED;                // the rows are 1.14d's
    d2d::rules::Rng rng(kSeed);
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
    set_map_seed(*data, kSeed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kPaladin, "Galen"));
    world.join(make(d2d::d2s::kBarbarian, "Rurik"), false);
    world.join(make(d2d::d2s::kDruid, "Bryn"), false);
    world.join(make(d2d::d2s::kSorceress, "Lyra"), false);
    auto& paladin = *world.players[0];
    auto& barbarian = *world.players[1];
    auto& druid = *world.players[2];
    auto& sorceress = *world.players[3];
    assert(paladin.party >= 0 && sorceress.party == paladin.party && barbarian.party == paladin.party);
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    auto& fight = world.fight;
    fight.enter(&open);
    fight.monsters.clear();
    const auto learn = [&](Fight::Hero& hero, const char* name, int points) {
        const int skill = data->skills.by_name.at(name);
        const auto& ids = data->skills.class_ids[std::size_t(hero.character.character_class)];
        const auto index = std::size_t(std::ranges::find(ids, skill) - ids.begin());
        assert(index < ids.size());
        hero.character.stats.skills[index] = std::uint8_t(points);
        return skill;
    };
    const auto place = [](Fight::Hero& hero, float x, float y) { hero.player.x = x; hero.player.y = y; };
    place(paladin, 20, 20); place(barbarian, 21, 20); place(druid, 20, 21); place(sorceress, 21, 21);
    std::uint32_t now = 3000 * kTickMs;
    const auto panel_of = [&](World::Player& hero) {
        world.act_as(hero);
        fight.update_fighters(now);
        return hero.character.panel;
    };

    // Salvation: the Sorceress's resistances rise by its aurastat, as the Paladin's own do.
    const auto bare = panel_of(sorceress);
    const auto bare_own = panel_of(paladin);
    paladin.aura = learn(paladin, "Salvation", 1);
    const auto shielded = panel_of(sorceress);
    const auto shielded_own = panel_of(paladin);
    for (std::size_t element = 0; element < 3; ++element) {
        assert(shielded.res[element] > bare.res[element]);
        assert(shielded.res[element] - bare.res[element] == shielded_own.res[element] - bare_own.res[element]);
    }
    // Not out of its range, nor outside the party, nor from a dead Paladin.
    place(sorceress, 60, 60);
    assert(panel_of(sorceress).res[0] == bare.res[0]);
    place(sorceress, 21, 21);
    const int party = std::exchange(sorceress.party, -1);
    assert(panel_of(sorceress).res[0] == bare.res[0]);
    sorceress.party = party;
    paladin.pmode = kModeDT;
    assert(panel_of(sorceress).res[0] == bare.res[0]);
    paladin.pmode = -1;
    assert(panel_of(sorceress).res[0] == shielded.res[0]);
    std::puts("OK: Salvation on the party");

    // Concentration's share reaches a second hero's spot (FUN_006461d0 reads the unit's state).
    paladin.aura = learn(paladin, "Concentration", 5);
    world.act_as(paladin);
    const int own_share = fight.concentration_share(20, 20, 4);
    world.act_as(sorceress);
    assert(own_share > 0 && fight.concentration_share(21, 21, 4) == own_share);
    std::puts("OK: Concentration on the party");

    // Conviction is on the monster: the Sorceress's bolts find its resistances lowered too.
    paladin.aura = 0;
    learn(paladin, "Concentration", 0);
    d2d::rules::Rng spawn{ 0x5eed };
    const auto zombie = std::size_t(std::ranges::find(data->monsters.types, "zombie1", &d2d::rules::MonType::id) - data->monsters.types.begin());
    assert(zombie < data->monsters.types.size());
    fight.monsters.push_back(make_monster(*data, int(zombie), 22.f, 20.f, spawn, 0));
    world.act_as(sorceress);
    const auto before = fight.target_of(0);
    paladin.aura = learn(paladin, "Conviction", 5);
    const auto after = fight.target_of(0);
    assert(after.res[2] < before.res[2]);                       // fire (ResFi)
    const auto lowered = after.res[2];
    world.act_as(paladin);
    assert(fight.target_of(0).res[2] == lowered);
    paladin.aura = 0;
    fight.monsters.clear();
    std::puts("OK: Conviction for everyone's hits");

    // The Druid's Oak Sage: more life for the Sorceress.
    const auto plain_life = panel_of(sorceress).bonus[d2d::d2s::kMaxLife];
    Fight::Pet sage;
    const auto totem = std::size_t(std::ranges::find(data->monsters.types, "oaksage", &d2d::rules::MonType::id) - data->monsters.types.begin());
    assert(totem < data->monsters.types.size());
    sage.monster = make_monster(*data, int(totem), 20.f, 22.f, spawn, 0);
    sage.monster.align = 2;
    sage.where = &open;
    sage.aura = data->skills.by_name.at("Oak Sage Aura");
    sage.aura_level = 5;
    druid.pets.push_back(std::move(sage));
    assert(panel_of(sorceress).bonus[d2d::d2s::kMaxLife] > plain_life);
    druid.pets.clear();
    assert(panel_of(sorceress).bonus[d2d::d2s::kMaxLife] == plain_life);
    std::puts("OK: Oak Sage on the party");

    // Battle Orders: once its nova reaches her, for the Barbarian's length and level.
    const auto calm_life = panel_of(paladin).bonus[d2d::d2s::kMaxLife];
    const int orders = learn(barbarian, "Battle Orders", 5);
    world.tick({}, now, now - kTickMs);
    world.act_as(barbarian);
    barbarian.character.stats.values[d2d::d2s::kMana] = 100 << 8;
    Fight::Caster shouting;
    shouting.level = 5;
    shouting.x = shouting.to_x = float(barbarian.player.x);
    shouting.y = shouting.to_y = float(barbarian.player.y);
    fight.fire(*data->skills.get(orders), now, shouting);
    const auto held = [&](const Fight::Hero& hero) {
        return std::ranges::count_if(hero.self_states, [&](const Fight::Hero::SelfState& state) { return state.skill == orders && state.level == 5; });
    };
    assert(held(barbarian) == 1 && held(sorceress) == 0);
    sorceress.party = -1;                                        // out of the party: it passes her by
    place(druid, 60, 60);                                        // too far off
    for (int frame = 0; frame < 60 && held(paladin) == 0; ++frame) { now += kTickMs; world.tick({}, now, now - kTickMs); }
    assert(held(paladin) == 1 && held(sorceress) == 0 && held(druid) == 0);
    assert(paladin.self_states.back().until >= barbarian.self_states.back().until);   // the same length, from when it got there
    assert(panel_of(paladin).bonus[d2d::d2s::kMaxLife] > calm_life);
    std::puts("OK: Battle Orders on the party");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_auras: %s\n", error.what());
    return 1;
}
