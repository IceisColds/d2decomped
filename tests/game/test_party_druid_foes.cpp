// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// A Druid beside the others against monsters that resist, bosses, and the others' own effects, on the 1.14d rows:
//   - an immune monster takes nothing: Eruption fire, Hurricane cold; Amplify Damage doubles his Tornado's (another's);
//   - Twister's stun: a champion shrugs off nine in ten, an act's boss all of them (FUN_0057aae0); Hurricane's chill
//     takes both; one after a War Cry's sets the stun's end anew, however short (FUN_00625310 at 0x57ac28);
//   - two Druids keep a bear and a spirit each, and two spirits raise nobody's life twice;
//   - a Paladin's Might is on his bear, and its kill gives the whole party its experience;
//   - his summons keep up with a walk, and stand in no hero's way in a gap two cells wide.

#include <ai.hpp>
#include <character.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <fight.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <skills.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    std::setvbuf(stdout, nullptr, _IONBF, 0);                  // what it measured, before an assert too
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int kSeed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, kSeed);
    assert(data);
    if (!data->patched) return D2D_TEST_SKIPPED;                // the rows are 1.14d's
    d2d::rules::Rng rng(kSeed);
    const auto skill_id = [&](const std::string& name) { return data->skills.by_name.at(name); };
    using Points = std::map<std::string, int>;
    const auto make = [&](int cls, const char* name, const Points& points) {
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.header.merc_seed = 77;
        character.header.merc_type = 0;                          // Act 1's rogue
        character.stats = fresh.stats;
        character.stats.values[d2d::d2s::kLevel] = 40;
        character.stats.values[d2d::d2s::kMaxLife] = character.stats.values[d2d::d2s::kLife] = 400 << 8;
        character.stats.values[d2d::d2s::kMaxMana] = character.stats.values[d2d::d2s::kMana] = 900 << 8;
        const auto& ids = data->skills.class_ids[std::size_t(cls)];
        for (const auto& [skill, many] : points) character.stats.skills[std::size_t(std::ranges::find(ids, skill_id(skill)) - ids.begin())] = std::uint8_t(many);
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, kSeed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kPaladin, "Galen", { { "Might", 10 } }));
    world.join(make(d2d::d2s::kDruid, "Rowan", { { "Oak Sage", 5 }, { "Summon Grizzly", 5 }, { "Summon Fenris", 1 }, { "Summon Spirit Wolf", 1 }, { "Raven", 3 }, { "Eruption", 10 },
                                                { "Twister", 10 }, { "Tornado", 10 }, { "Hurricane", 10 } })).offline_follower = true;
    world.join(make(d2d::d2s::kNecromancer, "Nox", { { "Amplify Damage", 10 } })).offline_follower = true;
    world.join(make(d2d::d2s::kBarbarian, "Rurik", { { "War Cry", 10 } })).offline_follower = true;
    world.join(make(d2d::d2s::kDruid, "Bryn", { { "Oak Sage", 5 }, { "Summon Grizzly", 5 }, { "Summon Fenris", 1 }, { "Summon Spirit Wolf", 1 }, { "Raven", 3 } })).offline_follower = true;
    auto& paladin = *world.players[0];
    auto& druid = *world.players[1];
    auto& necromancer = *world.players[2];
    auto& barbarian = *world.players[3];
    auto& other_druid = *world.players[4];
    world.act_as(world.lead());
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    open.warps.clear();
    world.level = &open;
    world.fight.enter(&open);
    auto& fight = world.fight;
    fight.monsters.clear();
    for (std::size_t i = 0; i < world.players.size(); ++i) {
        auto& who = *world.players[i];
        who.player.x = who.target_x = who.player.goal_x = 40.5f + float(i % 2);
        who.player.y = who.target_y = who.player.goal_y = 40.5f + float(i / 2);
        who.player.walking = false;
        who.player.path.clear();
        who.merc.reset();
    }
    std::uint32_t now = 3000 * kTickMs;
    constexpr int kFoe = 900000;
    // The scene's own monsters alone: what the level would bring in goes.
    const auto run = [&](int frames, const std::vector<Order>& orders = {}) {
        for (int frame = 0; frame < frames; ++frame) {
            now += kTickMs;
            std::erase_if(fight.monsters, [](const Monster& foe) { return foe.id < kFoe || foe.id > kFoe + 100; });
            world.tick(frame == 0 ? orders : std::vector<Order>{}, now, now - kTickMs);
        }
    };
    const auto cast = [&](World::Player& caster, const char* name, float x, float y, int unit = -1, int frames = 40) {
        caster.character.stats.values[d2d::d2s::kMana] = caster.character.stats.values[d2d::d2s::kMaxMana];
        run(frames, { { caster.id, cmd::UseSkill{ skill_id(name), x, y, unit, false } } });
    };
    const auto pet_of = [&](World::Player& owner, const char* name) -> Fight::Pet* {
        const auto found = std::ranges::find_if(owner.pets, [&](const Fight::Pet& pet) { return pet.skill == skill_id(name) && pet.monster.alive(); });
        return found == owner.pets.end() ? nullptr : &*found;
    };
    const auto max_life = [](const World::Player& who) { return who.character.stats.values[d2d::d2s::kMaxLife]; };
    constexpr int kLife = 1000000;
    const auto stand = [&](const char* type_name, d2d::rules::Boss boss, int difficulty) {
        const auto type = std::size_t(std::ranges::find(data->monsters.types, type_name, &d2d::rules::MonType::id) - data->monsters.types.begin());
        assert(type < data->monsters.types.size());
        d2d::rules::Rng spawn{ 0x5eed };
        fight.monsters.clear();
        auto& foe = fight.monsters.emplace_back(make_monster(*data, int(type), 42.5f, 40.5f, spawn, difficulty));
        foe.id = kFoe;
        foe.boss = boss;
        foe.stats.regen = 0;
        foe.hit_points = foe.stats.hit_points = kLife;
    };
    struct Struck { std::int64_t damage = 0; int chilled = 0, stunned = 0; };
    // Ten seconds of his skill, the monster held where it stands.
    const auto struck_by = [&](const char* name, bool cursed = false) {
        Struck struck;
        for (int frame = 0; frame < 250; ++frame) {
            auto& target = fight.monsters.front();
            target.unit.x = 42.5f; target.unit.y = 40.5f;
            target.next_act = now + 1000;
            for (auto& member : world.players) {
                auto& values = member->character.stats.values;
                values[d2d::d2s::kMana] = values[d2d::d2s::kMaxMana];
                values[d2d::d2s::kLife] = values[d2d::d2s::kMaxLife];
            }
            world.act_as(druid);
            const bool ready = druid.pmode < 0 && fight.skill_status(skill_id(name), now) == 0;
            world.act_as(world.lead());
            std::vector<Order> orders;
            const float aim = float(frame % 7) * 0.2f - 0.6f;       // a Tornado's way is its target's subtile's
            if (ready) orders.push_back({ druid.id, cmd::UseSkill{ skill_id(name), 42.5f + aim, 40.5f, -1, false } });
            if (cursed && frame % 100 == 0) orders.push_back({ necromancer.id, cmd::UseSkill{ skill_id("Amplify Damage"), 42.5f, 40.5f, -1, false } });
            run(1, orders);
            const auto& after = fight.monsters.front();
            struck.chilled += after.chill_until > now;
            struck.stunned += after.stunned_until > now;
        }
        struck.damage = kLife - fight.monsters.front().hit_points;
        std::printf("%s%s: %lld, chilled %d, stunned %d of 250\n", name, cursed ? " on the cursed" : "", static_cast<long long>(struck.damage), struck.chilled, struck.stunned);
        fight.monsters.clear();
        run(300);                                                   // a Hurricane blows ten seconds
        return struck;
    };
    using d2d::rules::Boss;
    constexpr int kNormal = 0, kHell = 2;
    const auto fire_immune = data->monsters.types[std::size_t(std::ranges::find(data->monsters.types, "fallen2", &d2d::rules::MonType::id) - data->monsters.types.begin())].diff[kHell].res[2];
    assert(fire_immune >= 100);
    stand("fallen2", Boss::none, kHell);
    assert(struck_by("Eruption").damage == 0);
    stand("clawviper3", Boss::none, kHell);                          // immune to cold
    const auto cold = struck_by("Hurricane");
    assert(cold.damage == 0);

    stand("goatman2", Boss::none, kNormal);
    const auto plain = struck_by("Tornado");
    stand("goatman2", Boss::none, kNormal);
    const auto doubled = struck_by("Tornado", true);
    assert(plain.damage > 0 && doubled.damage * 10 > plain.damage * 17 && doubled.damage * 10 < plain.damage * 23);

    stand("goatman2", Boss::none, kNormal);
    const auto stunned = struck_by("Twister");
    stand("goatman2", Boss::champion, kNormal);
    const auto shrugged = struck_by("Twister");
    assert(stunned.stunned > 50 && shrugged.stunned * 3 < stunned.stunned && shrugged.damage > 0);
    stand("duriel", Boss::none, kNormal);
    assert(struck_by("Twister").stunned == 0);
    stand("duriel", Boss::none, kNormal);
    const auto boss_chill = struck_by("Hurricane");
    assert(boss_chill.damage > 0 && boss_chill.chilled > 0);
    stand("goatman2", Boss::champion, kNormal);
    assert(struck_by("Hurricane").chilled > 100);

    // A War Cry's stun, then a Twister's: the later one's end stands.
    stand("goatman2", Boss::none, kNormal);
    barbarian.player.x = barbarian.target_x = barbarian.player.goal_x = 42.5f; barbarian.player.y = barbarian.target_y = barbarian.player.goal_y = 41.5f;
    std::uint32_t cry_until = 0, twister_until = 0;
    for (int tries = 0; tries < 10 && cry_until <= now + 1000; ++tries) { cast(barbarian, "War Cry", 42.5f, 41.5f, -1, 15); cry_until = fight.monsters.front().stunned_until; }
    assert(cry_until > now + 1000);
    for (int tries = 0; tries < 30 && twister_until == 0; ++tries) {
        fight.monsters.front().unit.x = 42.5f; fight.monsters.front().unit.y = 40.5f;
        cast(druid, "Twister", 42.1f + float(tries % 5) * 0.2f, 40.5f, -1, 12);
        if (const auto until = fight.monsters.front().stunned_until; until != cry_until) twister_until = until;
    }
    std::printf("stunned till %u by the War Cry, till %u after a Twister, at %u\n", cry_until, twister_until, now);

    // Two Druids' summons side by side.
    fight.monsters.clear();
    run(40);
    const auto bare = max_life(paladin);
    cast(druid, "Oak Sage", 40.5f, 39.5f);
    const auto one = max_life(paladin);
    cast(other_druid, "Oak Sage", 40.5f, 43.5f);
    const auto two = max_life(paladin);
    std::printf("Galen: %lld bare, %lld with a spirit, %lld with two\n", static_cast<long long>(bare >> 8), static_cast<long long>(one >> 8), static_cast<long long>(two >> 8));
    assert(one > bare && two == one);
    for (auto* owner : { &druid, &other_druid }) {
        cast(*owner, "Summon Grizzly", 42.5f, 39.5f);
        cast(*owner, "Raven", 42.5f, 39.5f);
    }
    for (auto* owner : { &druid, &other_druid }) assert(pet_of(*owner, "Oak Sage") && pet_of(*owner, "Summon Grizzly") && pet_of(*owner, "Raven"));

    // Might on the bear, and the bear's kill.
    paladin.character.stats.values[d2d::d2s::kMana] = max_life(paladin);
    run(60, { { paladin.id, cmd::SelectSkill{ skill_id("Might"), false } } });
    const auto& mighty = pet_of(druid, "Summon Grizzly")->buff_stats;
    const auto found = mighty.find(d2d::d2s::kDamagePercent);
    std::printf("the bear's damage %+d%%\n", found == mighty.end() ? 0 : int(found->second));
    assert(found != mighty.end() && found->second > 0);
    std::vector<std::int64_t> had;
    for (const auto& member : world.players) had.push_back(member->character.stats.get(d2d::d2s::kExp));
    other_druid.pets.clear();
    stand("goatman2", Boss::none, kNormal);
    fight.monsters.front().hit_points = fight.monsters.front().stats.hit_points = 200;
    int fought = 0;
    for (; fought < 1500 && fight.monsters.front().alive(); ++fought) run(1);
    std::printf("the bear and the raven killed it in %d frames\n", fought);
    assert(!fight.monsters.front().alive());
    for (std::size_t i = 0; i < world.players.size(); ++i) assert(world.players[i]->character.stats.get(d2d::d2s::kExp) > had[i]);
    fight.monsters.clear();

    // A walk of fifteen cells through a gap two cells wide, the summons after him; then back through them.
    const int subtiles = open.ds1.width() * 5;
    for (int col = 100; col < 300 && col < subtiles; ++col)
        if (col < 200 || col >= 210) open.walk[std::size_t(48 * 5) * std::size_t(subtiles) + std::size_t(col)] = 0x0001;
    const auto walk = [&](float to_y) {
        int frames = 0;
        for (; frames < 400 && std::ranges::any_of(world.players, [&](const auto& member) { return std::abs(member->player.y - to_y) > 1.5f; }); ++frames) {
            std::vector<Order> orders;
            if (frames % 10 == 0) for (const auto& member : world.players) orders.push_back({ member->id, cmd::Move{ member->player.x, to_y, true } });
            run(1, orders);
        }
        return frames;
    };
    barbarian.player.x = barbarian.target_x = barbarian.player.goal_x = 41.5f;   // in line with the gap
    barbarian.player.y = barbarian.target_y = barbarian.player.goal_y = 42.5f;
    const int there = walk(55.5f);
    run(200);
    for (const char* name : { "Oak Sage", "Summon Grizzly", "Raven" }) {
        const auto* pet = pet_of(druid, name);
        assert(pet);
        const float off = std::hypot(pet->monster.unit.x - druid.player.x, pet->monster.unit.y - druid.player.y);
        std::printf("%s: %.1f cells off after the walk\n", name, double(off));
        assert(off < 8.f);
    }
    const int back = walk(40.5f);
    std::printf("there in %d frames, back in %d\n", there, back);
    assert(there < 400 && back < there * 3 / 2);
    std::puts("OK: a Druid among resistances, bosses and the others' effects");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_druid_foes: %s\n", error.what());
    return 1;
}
