// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// The Paladin companion fights with the game's own Paladin skills through the hireling's turn:
// his blows land at their swing's pace, Zeal strikes its run of hits, Blessed Hammer's missile
// kills, Holy Shield goes up, Might reaches the player; and the sidecar keeps every bit of a
// real item. Needs the data.

#include <ai.hpp>
#include <ai/units.hpp>
#include <character.hpp>
#include <character_store.hpp>
#include <companion.hpp>
#include <companion/companion.hpp>
#include <d2s_items.hpp>
#include <fight.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <monsters.hpp>
#include <replication.hpp>
#include <rules.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

namespace {

d2d::d2s::Item worn(const char* code, int slot) {
    d2d::d2s::Item item;
    item.code = code;
    item.location = d2d::d2s::item_location::kEquipped;
    item.slot = std::uint8_t(slot);
    item.max_durability = item.durability = 50;
    item.identified = true;
    item.quality = 2;
    return item;
}

}  // namespace

int main() try {
    std::setvbuf(stdout, nullptr, _IONBF, 0);                 // an assert keeps what passed before it
    const char* mpq_dir = std::getenv("D2_MPQ_DIR");
    if (!mpq_dir || !fs::exists(fs::path(mpq_dir) / "d2data.mpq")) { std::puts("SKIP: no d2data.mpq (D2_MPQ_DIR)"); return D2D_TEST_SKIPPED; }
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    auto data = load_game_data(mpq_dir, patch ? fs::path(patch) : fs::path{}, 0x1234);
    assert(data);
    if (!data->patched) { std::puts("SKIP: needs the 1.14d data (D2_PATCH_INSTALLER)"); return D2D_TEST_SKIPPED; }
    namespace slots = d2d::d2s::body_location;

    // His tree is the class's: ids 96..125 in order, his constants the rows they name.
    const auto& ids = data->skills.class_ids[std::size_t(d2d::rules::kPaladinClass)];
    assert(ids.size() == std::size_t(d2d::rules::kCompanionSkillCount));
    for (int index = 0; index < d2d::rules::kCompanionSkillCount; ++index) assert(ids[std::size_t(index)] == d2d::rules::companion_skill_id(index));
    assert(data->skills.by_name.at("Holy Shield") == d2d::rules::kHolyShield && data->skills.by_name.at("Smite") == d2d::rules::kSmite);

    d2d::rules::Rng rng(7);
    auto made = new_character(*data, 0, "Archer", false, true, rng);
    Character character;
    character.character_class = 0;
    character.name = "Archer";
    character.expansion = true;
    character.header = made.header;
    character.stats = made.stats;
    character.stats.values[d2d::d2s::kLevel] = 30;
    character.items = made.items;
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    World world(&*data, -1, -1);
    world.paladin_companion = true;
    world.enter(character);
    auto& fight = world.fight;
    auto& hero = *world.actor;
    const auto* moor = data->level(d2d::rules::level_ids::kBloodMoor);
    assert(moor);
    Level open = *moor;
    std::ranges::fill(open.walk, std::uint16_t(0));
    open.npcs.clear();
    world.level = &open;
    const bool hired = companion_hire(world);
    assert(hired && hero.merc && hero.companion.level == 30);
    auto& merc = *hero.merc;
    hero.character.merc_items = { worn("ssd", slots::kRightArm), worn("buc", slots::kLeftArm) };
    fight.companion_level_stats();
    assert(fight.merc_gear().shield && fight.merc_fighter().block == 0);   // a Buckler: to Smite with, no block of its own
    // What the client gets, even in a single-player game, goes over as bytes: his look and his panel with it.
    {
        hero.character.name = "Archer";
        hero.companion.skills[2] = 3;
        hero.companion.pinned_aura = 98;
        fight.companion_level_stats();
        const auto sent = world.view();
        View got;
        ViewEncoder encoder;
        const bool applied = apply_view(*data, encode_view(*data, sent, encoder), got);
        assert(applied && got.merc && got.merc->npc && got.merc->npc->player_class == d2d::rules::kPaladinClass);
        assert(got.merc->npc->player_gfx == hero.companion_npc->player_gfx && got.merc->npc->player_gfx != Npc{}.player_gfx);
        assert(got.companion && got.merc_sheet && got.companion->companion.items.size() == 2 && got.companion->companion.pinned_aura == 98);
        assert(got.companion->companion.skills == hero.companion.skills && got.companion->levels == hero.companion_levels && got.companion->companion.level == 30);
        std::puts("OK: his look, gear and skills reach the client");
    }
    const int zombie = int(data->monsters.by_id.at("zombie1"));
    const Crowd crowd;
    std::uint32_t now = 40000;

    struct Bout { int frames = 0, blows = 0; bool used = false; };
    // `frames` of the fight against one zombie `gap` cells away that can't die (`life`), his attack and aura as given.
    const auto bout = [&](int skill, int aura, float gap, int life, int frames) {
        hero.companion.skills = {};
        hero.companion.pinned_skill = skill;
        hero.companion.pinned_aura = aura;
        for (const int id : { skill, aura }) if (const int index = d2d::rules::companion_skill_index(id); index >= 0) hero.companion.skills[std::size_t(index)] = 10;
        fight.companion_level_stats();
        hero.companion_skill_ready = 0;
        merc.mode = "NU"; merc.mode_until = 0; merc.scheduled_action_ms.reset();
        merc.unit.x = merc.unit.y = 10.5f;
        merc.hit_points = fight.merc_max_life();
        hero.merc_target = -1;
        hero.player.x = 10.5f; hero.player.y = 8.5f;
        fight.monsters.clear();
        d2d::rules::Rng make_rng{ 3 };
        fight.monsters.push_back(make_monster(*data, zombie, 10.5f + gap, 10.5f, make_rng, 0));
        fight.monsters.back().stats.hit_points = fight.monsters.back().hit_points = life;
        fight.monsters.back().stats.level = 30;                  // worth their experience
        fight.monsters.back().stats.exp = 100000;
        Bout out;
        for (; out.frames < frames && !fight.monsters.empty() && fight.monsters.front().alive(); ++out.frames, now += 40) {
            const int before = fight.monsters.front().hit_points;
            fight.world(true, now, 0.04f, crowd);
            hero.merc->hit_points = std::max(hero.merc->hit_points, 50);
            if (fight.monsters.empty() || fight.monsters.front().hit_points < before) ++out.blows;
            if (skill > 0 && hero.merc_skill == skill) out.used = true;
        }
        return out;
    };
    constexpr int kLong = 1000000;
    const auto plain = bout(-1, -1, 1.f, kLong, 500);
    assert(plain.blows > 5 && plain.blows < 100);               // a swing's pace, not a frame's
    const auto zeal = bout(data->skills.by_name.at("Zeal"), -1, 1.f, kLong, 500);
    assert(zeal.used && zeal.blows > plain.blows);
    const auto sacrifice = bout(data->skills.by_name.at("Sacrifice"), -1, 1.f, kLong, 200);
    assert(sacrifice.used && sacrifice.blows > 0);
    const auto smite = bout(d2d::rules::kSmite, -1, 1.f, kLong, 200);
    assert(smite.used && smite.blows > 0);
    const auto vengeance = bout(data->skills.by_name.at("Vengeance"), -1, 1.f, kLong, 200);
    assert(vengeance.used && vengeance.blows > 0);
    bool turned = false;                                        // Conversion's chance, over a few foes
    for (int foe = 0; foe < 20 && !turned; ++foe) {
        static_cast<void>(bout(data->skills.by_name.at("Conversion"), -1, 1.f, kLong, 200));
        turned = !fight.monsters.empty() && fight.monsters.front().align != 0;
    }
    assert(turned);
    const auto charge = bout(data->skills.by_name.at("Charge"), -1, 4.f, kLong, 300);
    assert(charge.used && charge.blows > 0);
    std::printf("OK: 500 frames land %d plain blows, %d of Zeal's; Sacrifice, Smite, Vengeance, Conversion and Charge land theirs\n", plain.blows, zeal.blows);

    const auto hammer = bout(data->skills.by_name.at("Blessed Hammer"), -1, 1.f, kLong, 600);
    assert(hammer.used && hammer.blows > 0);
    const auto bolt = bout(data->skills.by_name.at("Holy Bolt"), -1, 4.f, kLong, 300);
    assert(bolt.used && bolt.blows > 0);                        // a zombie is undead
    const auto heavens = bout(data->skills.by_name.at("Fist of the Heavens"), -1, 4.f, kLong, 300);
    assert(heavens.used && heavens.blows > 0);
    std::printf("OK: Blessed Hammer, Holy Bolt and Fist of the Heavens hit (%d, %d, %d)\n", hammer.blows, bolt.blows, heavens.blows);

    // A kill is the fight's own: his share of the experience, and the player's.
    hero.character.stats.values[d2d::d2s::kLevel] = 31;         // a hireling at the player's level earns none
    const auto his_exp = hero.companion.exp;
    const auto player_exp = hero.character.stats.get(d2d::d2s::kExp);
    const auto killed = bout(-1, -1, 1.f, 1, 500);
    assert(killed.frames < 500 && hero.companion.exp > his_exp && hero.character.stats.get(d2d::d2s::kExp) > player_exp);

    // Might: on himself and on the player by him; Holy Fire burns what's near.
    const int might = data->skills.by_name.at("Might");
    assert(fight.friendly_auras(hero.player.x, hero.player.y).empty());
    static_cast<void>(bout(-1, might, 1.f, kLong, 10));
    const auto auras = fight.friendly_auras(hero.player.x, hero.player.y);
    assert(auras.size() == 1 && auras[0].skill->id == might && auras[0].level == 10);
    const auto fire = bout(-1, data->skills.by_name.at("Holy Fire"), 3.f, kLong, 60);
    assert(fire.blows > 0);
    std::puts("OK: his kills pay both, Might covers the player, Holy Fire burns");

    // Holy Shield goes up by itself while he holds a shield, and blocks more.
    hero.character.merc_items = { worn("ssd", slots::kRightArm), worn("lrg", slots::kLeftArm) };
    const int bare = fight.merc_fighter().block;
    hero.companion.skills = {};
    hero.companion.skills[std::size_t(d2d::rules::companion_skill_index(d2d::rules::kHolyShield))] = 10;
    hero.companion.pinned_aura = hero.companion.pinned_skill = -1;
    fight.companion_level_stats();
    for (int frame = 0; frame < 300 && hero.merc_buff.skill != d2d::rules::kHolyShield; ++frame, now += 40) fight.world(true, now, 0.04f, crowd);
    assert(hero.merc_buff.skill == d2d::rules::kHolyShield && fight.merc_fighter().block > bare);
    companion_merc_item(world, slots::kLeftArm, now);
    assert(hero.held && !fight.merc_gear().shield && hero.merc_buff.skill < 0);
    companion_merc_item(world, slots::kLeftArm, now);
    assert(!hero.held && fight.merc_gear().shield);
    // Removing the shield during a cast must also cancel its pending action frame.
    hero.merc_skill = d2d::rules::kHolyShield;
    hero.merc->struck = false;
    companion_merc_item(world, slots::kLeftArm, now);
    assert(hero.held && hero.merc->struck && hero.merc_buff.skill < 0);
    companion_merc_item(world, slots::kLeftArm, now);
    assert(!hero.held && fight.merc_gear().shield);
    std::puts("OK: Holy Shield improves block and ends on unequip");

    // Death by the fight: dead till he's paid for, no header touched.
    const auto header_dead = hero.character.header.merc_dead;
    fight.monsters.clear();
    std::vector<Foe> side{ fight.player_foe(now), fight.merc_foe(now) };
    side[1].damage = 1000000;
    fight.hurt_side(side, now);
    assert(hero.merc->mode == "DT");
    for (int frame = 0; frame < 300 && !hero.companion.dead; ++frame, now += 40) fight.world(true, now, 0.04f, crowd);
    assert(hero.companion.dead && !hero.companion_unit && hero.character.header.merc_dead == header_dead);
    hero.character.stats.values[d2d::d2s::kGold] = 50000;
    const auto back = companion_resurrect(world);
    assert(back == d2d::rules::Trade::hireling && hero.merc && hero.merc->alive());
    std::puts("OK: killed, then revived for gold");

    // The sidecar keeps an item's bits: sockets, affixes, durability, ethereal.
    auto sword = worn("ssd", slots::kRightArm);
    sword.ilvl = 20;
    sword.ethereal = true;
    sword.durability = 13;
    sword.socketed = true;
    sword.sockets = 2;
    hero.character.merc_items = { sword };
    const auto dir = fs::temp_directory_path() / "d2d-companion-fight-test";
    fs::create_directories(dir);
    assert(data->item_tables);
    CharacterStore store{ dir, &*data->item_tables };
    world.characters = &store;
    const auto why = companion_store(world);
    assert(why.empty());
    hero.character.merc_items.clear();
    companion_load(world);
    fs::remove_all(dir);
    assert(hero.companion.hired && hero.character.merc_items.size() == 1);
    const auto& read = hero.character.merc_items.front();
    assert(read.code == "ssd" && read.slot == slots::kRightArm && read.ethereal && read.durability == 13 && read.sockets == 2 && read.ilvl == 20);
    std::puts("OK: the sidecar keeps an ethereal two-socket sword as it was");
    return 0;
} catch (const std::exception& error) {
    std::printf("test_companion_fight: %s\n", error.what());
    return 1;
}
