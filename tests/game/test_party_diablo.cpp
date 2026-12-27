// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party against Diablo (d2d's own: game.exe has no offline party): the Paladin's Resist Fire
// in the Chaos Sanctuary, the leading Sorceress's Static Field on him down to a twelfth of his life and
// her mana kept for nothing better, and a leader low on life who stays while he's half dead and a
// follower stands to raise her.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <ds1.hpp>
#include <fighter.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <monsters.hpp>
#include <quests.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    namespace areas = d2d::rules::level_ids;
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
        character.items = std::move(fresh.items);
        character.stats.values[d2d::d2s::kLevel] = 28;
        character.stats.values[d2d::d2s::kMaxLife] = character.stats.values[d2d::d2s::kLife] = 250 << 8;
        character.stats.values[d2d::d2s::kMaxMana] = character.stats.values[d2d::d2s::kMana] = 150 << 8;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    const auto learn = [&](Character& character, const char* name, int points) {
        const auto& ids = data->skills.class_ids[std::size_t(character.character_class)];
        const int skill = data->skills.by_name.at(name);
        character.stats.skills[std::size_t(std::ranges::find(ids, skill) - ids.begin())] = std::uint8_t(points);
        return skill;
    };
    auto sorceress = make(d2d::d2s::kSorceress, "Leader");
    const int field = learn(sorceress, "Static Field", 5), ball = learn(sorceress, "Fire Ball", 12);
    auto paladin = make(d2d::d2s::kPaladin, "Guard");
    learn(paladin, "Blessed Hammer", 8);
    const int concentration = learn(paladin, "Concentration", 5);
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(sorceress));
    world.join(std::move(paladin)).offline_follower = true;
    auto& lead = world.lead();
    auto& guard = *world.players.back();
    const auto send_to = [&](int id) {
        const Level* level = data->level(id);
        assert(level);
        world.act_as(lead);
        const auto [spot_x, spot_y] = level->nearest_free(float(level->ds1.width()) / 2, float(level->ds1.height()) / 2);
        world.arrive(level, spot_x, spot_y, "the test");
    };

    // Resist Fire in the Chaos Sanctuary's fights only, and only once it's learned.
    send_to(areas::kChaosSanctuary);
    world.act_as(guard);
    assert(d2d::autopilot::aura_for(world, true) == concentration);
    const int resist = learn(guard.character, "Resist Fire", 1);
    assert(d2d::autopilot::aura_for(world, true) == resist && d2d::autopilot::aura_for(world, false) != resist);
    // Off again with the hero's death, though it stays the right button's: a hero raised puts it on once more.
    const auto puts_on = [&] {
        d2d::autopilot::Fighter fighter;
        std::vector<Command> commands;
        static_cast<void>(fighter.buff(world, commands, true));
        return std::ranges::any_of(commands, [&](const Command& command) {
            const auto* select = std::get_if<cmd::SelectSkill>(&command);
            return select && select->skill == resist; });
    };
    guard.character.header.right_skill = std::uint32_t(resist);
    guard.aura = resist;
    assert(!puts_on());
    guard.aura = 0;
    assert(puts_on());
    send_to(areas::kRiverOfFlame);
    world.act_as(guard);
    assert(d2d::autopilot::aura_for(world, true) == concentration);
    std::puts("OK: Resist Fire in the Chaos Sanctuary");

    // Diablo three cells from her, the Paladin beside him, and no one else about.
    send_to(areas::kChaosSanctuary);
    world.fight.monsters.clear();
    const auto [beast_x, beast_y] = world.level->nearest_free(lead.player.x + 3.f, lead.player.y);
    auto beast = make_monster(*data, d2d::rules::TerrorQuest::kDiablo, beast_x, beast_y, rng, 0, true, 1, world.level->id);
    beast.aware = true;
    world.fight.add_monster(std::move(beast), world.level);
    auto& diablo = world.fight.monsters.back();
    std::tie(guard.player.x, guard.player.y) = world.level->nearest_free(beast_x, beast_y + 1.5f);
    world.act_as(lead);
    // The skill she uses with him so far off, 0 if she walks, -1 for neither.
    const auto cast = [&](int percent, float off) {
        diablo.unit.x = lead.player.x + off;
        diablo.unit.y = lead.player.y;
        diablo.hit_points = diablo.stats.hit_points * percent / 100;
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        for (int tick = 0; tick < 20; ++tick) fighter.tick();
        fighter.fight(world, walker, commands, 14.f);
        const auto used = std::ranges::find_if(commands, [](const Command& command) { return std::holds_alternative<cmd::UseSkill>(command); });
        if (used != commands.end()) return std::get<cmd::UseSkill>(*used).skill;
        return std::ranges::any_of(commands, [](const Command& command) { return std::holds_alternative<cmd::Move>(command); }) ? 0 : -1;
    };
    const int stepping = cast(20, 5.5f), hurt = cast(20, 1.5f), nearly_dead = cast(5, 3.f);
    lead.character.stats.values[d2d::d2s::kMana] = 40 << 8;
    const int dry = cast(5, 3.f);
    lead.character.stats.values[d2d::d2s::kMana] = 150 << 8;
    std::printf("Diablo at 20%%: far off %d, beside him %d, at 5%%: %d, at 5%% on her last mana: %d (field %d, ball %d)\n", stepping, hurt, nearly_dead, dry, field, ball);
    assert(stepping == 0 && hurt == field && nearly_dead == ball && dry == ball);
    std::puts("OK: Static Field on Diablo");

    // A seal's guardian under two fifths of his life: her Fire Ball, unless he's proof against fire.
    const int diablo_type = diablo.type;
    const auto diablo_res = diablo.boss_res;
    diablo.type = data->monsters.row("fingermage3");
    diablo.boss = d2d::rules::Boss::superunique;
    diablo.boss_res = {};
    const int burns = cast(20, 1.5f);
    diablo.boss_res[2] = 75;                 // Fire Enchanted
    const int proof = cast(20, 1.5f), nearly = cast(2, 1.5f);
    const int blast = learn(lead.character, "Ice Blast", 3);
    const int frozen = cast(20, 1.5f), whole = cast(100, 1.5f);
    learn(lead.character, "Ice Blast", 0);
    std::printf("a guardian at 20%%: %d, proof against fire %d, at 2%%: %d, with Ice Blast %d (%d), whole %d\n", burns, proof, nearly, frozen, blast, whole);
    assert(burns == ball && proof == field && nearly != field && frozen == blast && whole == field);
    diablo.type = diablo_type;
    diablo.boss = d2d::rules::Boss::none;
    diablo.boss_res = diablo_res;
    std::puts("OK: Static Field right down on one fire doesn't hurt");

    // A fifth of her life left: out of the game, but not from a Diablo half dead with the Paladin up.
    const auto leaves = [&](int percent) {
        diablo.hit_points = diablo.stats.hit_points * percent / 100;
        lead.character.stats.values[d2d::d2s::kLife] = lead.character.stats.get(d2d::d2s::kMaxLife) / 5;
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        return brain.tick(d2d::autopilot::snapshot_from(world)).action == d2d::autopilot::ClientAction::save_and_restart;
    };
    assert(leaves(80) && !leaves(30));
    guard.ghost = true;
    assert(leaves(30));
    guard.ghost = false;
    lead.character.header.status |= 0x04;   // hardcore
    assert(leaves(30));
    std::puts("OK: she stays with Diablo half dead");
    // With Baal while she has a potion, whole or not, the Paladin up or not.
    lead.character.header.status &= ~0x04;
    const int seals_boss = std::exchange(diablo.type, d2d::rules::EveQuest::kBaal);
    guard.ghost = true;
    assert(!leaves(80));
    guard.ghost = false;
    diablo.type = seals_boss;
    lead.character.header.status |= 0x04;
    // Alone while there's a potion left.
    lead.character.header.status &= ~0x04;
    world.players.pop_back();
    world.act_as(lead);
    std::erase_if(lead.character.items, [](const auto& item) { return d2d::autopilot::is_potion(item.code); });
    assert(world.players.size() == 1 && leaves(30));
    auto& potion = lead.character.items.emplace_back();
    potion.id = 9900;
    potion.code = "hp3";
    potion.quality = 2;
    potion.identified = true;
    potion.location = d2d::d2s::item_location::kBelt;
    assert(leaves(80) && !leaves(30));
    // Baal, whole or not; not with nothing left to drink.
    diablo.type = d2d::rules::EveQuest::kBaal;
    assert(!leaves(80));
    lead.character.items.pop_back();
    assert(leaves(80) && leaves(30));
    std::puts("OK: alone too, with a potion left");

    // An ordinary one fire hardly hurts, in Baal's throne room alone: every one of a wave has to die there.
    world.fight.heroes.assign(1, &lead);              // the Paladin's gone
    lead.character.stats.values[d2d::d2s::kLife] = lead.character.stats.get(d2d::d2s::kMaxLife);
    const auto fields = [&](int area) {
        send_to(area);
        world.fight.monsters.clear();
        auto last = make_monster(*data, data->monsters.row("baalminion1"), lead.player.x + 1.5f, lead.player.y, rng, 1, true, 1, world.level->id);
        last.aware = true;
        world.fight.add_monster(std::move(last), world.level);
        world.act_as(lead);
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        for (int tick = 0; tick < 20; ++tick) fighter.tick();
        fighter.fight(world, walker, commands, 14.f);
        return std::ranges::any_of(commands, [&](const Command& command) {
            const auto* use = std::get_if<cmd::UseSkill>(&command);
            return use && use->skill == field; });
    };
    assert(!fields(areas::kChaosSanctuary) && fields(areas::kThroneOfDestruction));
    std::puts("OK: Static Field on the last of a wave");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_diablo: %s\n", error.what());
    return 1;
}
