// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// A Druid's skills among the others, on the 1.14d rows, he a follower with another hero behind him:
//   - Oak Sage's life reaches every hero, a mercenary and the summons (FUN_005cf010 -> FUN_005cedc0 tests no unit
//     type: tools/emu/max_life_share.py), each keeping its share of its life; it goes with the spirit, and Battle
//     Orders stands beside it;
//   - his other summons stand beside the Necromancer's: a spirit, a bear and a golem, one of each of his own;
//   - Cyclone Armor takes for him alone;
//   - Eruption, Twister, Tornado and Hurricane hurt the monster and nobody of the party; Hurricane chills, Twister
//     stuns; a kill gives the whole party its experience.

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
    world.enter(make(d2d::d2s::kSorceress, "Lyra", {}));
    world.join(make(d2d::d2s::kDruid, "Rowan", { { "Oak Sage", 5 }, { "Summon Grizzly", 5 }, { "Summon Fenris", 1 }, { "Summon Spirit Wolf", 1 }, { "Raven", 3 }, { "Cyclone Armor", 5 }, { "Eruption", 10 },
                                                { "Twister", 10 }, { "Tornado", 10 }, { "Hurricane", 10 } })).offline_follower = true;
    world.join(make(d2d::d2s::kBarbarian, "Rurik", { { "Battle Orders", 5 } })).offline_follower = true;
    world.join(make(d2d::d2s::kNecromancer, "Nox", { { "Clay Golem", 5 } })).offline_follower = true;
    auto& sorceress = *world.players[0];
    auto& druid = *world.players[1];
    auto& barbarian = *world.players[2];
    auto& necromancer = *world.players[3];
    world.act_as(world.lead());
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    open.warps.clear();
    world.level = &open;
    world.fight.enter(&open);
    auto& fight = world.fight;
    fight.monsters.clear();
    const auto place = [](World::Player& who, float x, float y) {
        who.player.x = who.target_x = who.player.goal_x = x;
        who.player.y = who.target_y = who.player.goal_y = y;
        who.player.walking = false;
        who.player.path.clear();
    };
    place(sorceress, 40.5f, 40.5f); place(druid, 41.5f, 40.5f); place(barbarian, 40.5f, 41.5f); place(necromancer, 41.5f, 41.5f);
    world.spawn_merc();
    assert(sorceress.merc);
    std::uint32_t now = 3000 * kTickMs;
    std::vector<Monster> foes;                                    // what stands there each frame
    const auto run = [&](int frames, const std::vector<Order>& orders = {}) {
        for (int frame = 0; frame < frames; ++frame) {
            now += kTickMs;
            if (foes.empty()) fight.monsters.clear();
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
    const auto life = [](const World::Player& who) { return who.character.stats.values[d2d::d2s::kLife]; };
    const auto max_life = [](const World::Player& who) { return who.character.stats.values[d2d::d2s::kMaxLife]; };
    const auto merc_max = [&] { world.act_as(sorceress); const int most = fight.merc_max_life(); world.act_as(world.lead()); return most; };

    // The summons: each owner's own, side by side.
    cast(necromancer, "Clay Golem", 42.5f, 42.5f);
    cast(druid, "Summon Grizzly", 42.5f, 39.5f);
    cast(druid, "Raven", 42.5f, 39.5f);
    run(1);
    assert(pet_of(necromancer, "Clay Golem") && pet_of(druid, "Summon Grizzly") && pet_of(druid, "Raven"));
    const int bear_bare = pet_of(druid, "Summon Grizzly")->monster.stats.hit_points, golem_bare = pet_of(necromancer, "Clay Golem")->monster.stats.hit_points;

    // Oak Sage, everyone at half their life.
    std::vector<std::int64_t> bare;
    for (const auto& member : world.players) { bare.push_back(max_life(*member)); member->character.stats.values[d2d::d2s::kLife] = max_life(*member) / 2; }
    const int merc_bare = merc_max();
    sorceress.merc->hit_points = merc_bare / 2;
    pet_of(necromancer, "Clay Golem")->monster.hit_points = golem_bare / 2;
    cast(druid, "Oak Sage", 40.5f, 39.5f, -1, 30);
    assert(pet_of(druid, "Oak Sage") && pet_of(druid, "Summon Grizzly") && pet_of(necromancer, "Clay Golem"));
    const auto* aura = data->skills.get(pet_of(druid, "Oak Sage")->aura);
    const int percent = 30 + 5 * (pet_of(druid, "Oak Sage")->aura_level - 1);
    assert(aura && percent == 50);
    const auto near_to = [](std::int64_t value, std::int64_t want, std::int64_t slack) { return value >= want - slack && value <= want + slack; };
    for (std::size_t i = 0; i < world.players.size(); ++i) {
        std::printf("%s: %lld of %lld, was %lld\n", world.players[i]->character.name.c_str(), static_cast<long long>(life(*world.players[i]) >> 8), static_cast<long long>(max_life(*world.players[i]) >> 8), static_cast<long long>(bare[i] >> 8));
        assert(max_life(*world.players[i]) > bare[i] * (90 + percent) / 100);
        assert(near_to(life(*world.players[i]), max_life(*world.players[i]) / 2, 20 << 8));        // the share it had, and its regeneration
    }
    const int merc_sage = merc_max(), golem_sage = pet_of(necromancer, "Clay Golem")->monster.stats.hit_points, bear_sage = pet_of(druid, "Summon Grizzly")->monster.stats.hit_points;
    std::printf("the merc %d, was %d; the golem %d, was %d; the bear %d, was %d\n", merc_sage, merc_bare, golem_sage, golem_bare, bear_sage, bear_bare);
    assert(near_to(merc_sage, merc_bare + merc_bare * percent / 100, 2));
    assert(near_to(golem_sage, golem_bare + golem_bare * percent / 100, 2) && near_to(bear_sage, bear_bare + bear_bare * percent / 100, 2));
    assert(near_to(pet_of(necromancer, "Clay Golem")->monster.hit_points, golem_sage / 2, golem_sage / 10));

    // One spirit at a time, and Battle Orders beside it: the two percents add, and each goes alone.
    cast(druid, "Oak Sage", 40.5f, 39.5f, -1, 30);
    cast(druid, "Oak Sage", 40.5f, 39.5f, -1, 30);
    assert(std::ranges::count(druid.pets, skill_id("Oak Sage"), &Fight::Pet::skill) == 1);
    const auto sage_life = max_life(sorceress);
    cast(barbarian, "Battle Orders", 40.5f, 41.5f, -1, 60);
    const auto both_life = max_life(sorceress);
    const int both_merc = merc_max(), both_golem = pet_of(necromancer, "Clay Golem")->monster.stats.hit_points;
    assert(both_life > sage_life && both_merc > merc_sage && both_golem > golem_sage);
    pet_of(druid, "Oak Sage")->monster.hit_points = 0;           // the spirit falls
    set_mode(*data, std::ranges::find(druid.pets, skill_id("Oak Sage"), &Fight::Pet::skill)->monster, "DT", now);
    run(3);
    const auto orders_life = max_life(sorceress);
    std::printf("Lyra: %lld bare, %lld with the spirit, %lld with Battle Orders too, %lld with those alone\n", static_cast<long long>(bare[0] >> 8), static_cast<long long>(sage_life >> 8),
                static_cast<long long>(both_life >> 8), static_cast<long long>(orders_life >> 8));
    assert(near_to(both_life - orders_life, sage_life - bare[0], 512) && orders_life > bare[0]);
    assert(near_to(both_merc - merc_max(), merc_sage - merc_bare, 2));
    assert(near_to(both_golem - pet_of(necromancer, "Clay Golem")->monster.stats.hit_points, golem_sage - golem_bare, 2));
    for (const auto& member : world.players) assert(life(*member) <= max_life(*member));

    // Cyclone Armor is his: nobody else's pool, and spent it is gone.
    cast(druid, "Cyclone Armor", 41.5f, 40.5f);
    assert(druid.absorb_pool > 0 && sorceress.absorb_pool == 0 && barbarian.absorb_pool == 0 && necromancer.absorb_pool == 0);

    // His skills on a monster in the middle of the party: it is hurt, chilled, stunned; nobody of the party is.
    const auto struck_by = [&](const char* name, float off, bool on_foe) {
        const auto spawned = std::size_t(std::ranges::find(data->monsters.types, "goatman2", &d2d::rules::MonType::id) - data->monsters.types.begin());
        assert(spawned < data->monsters.types.size());
        d2d::rules::Rng spawn{ 0x5eed };
        struct Struck { std::int64_t damage = 0; bool chilled = false, stunned = false, moved = false; } struck;
        constexpr int kLife = 100000;
        foes.push_back(make_monster(*data, int(spawned), 41.5f + off, 40.5f, spawn, 0));
        fight.monsters = foes;
        auto& foe = fight.monsters.front();
        foe.id = 900000;
        foe.stats.regen = 0;
        foe.hit_points = foe.stats.hit_points = kLife;
        for (auto& member : world.players) member->character.stats.values[d2d::d2s::kLife] = max_life(*member);
        for (int frame = 0; frame < 250; ++frame) {
            auto& target = fight.monsters.front();
            target.unit.x = 41.5f + off; target.unit.y = 40.5f;
            target.next_act = now + 1000;                          // it stands there
            druid.character.stats.values[d2d::d2s::kMana] = druid.character.stats.values[d2d::d2s::kMaxMana];
            world.act_as(druid);
            const bool ready = druid.pmode < 0 && fight.skill_status(skill_id(name), now) == 0;
            world.act_as(world.lead());
            const float aim = float(frame % 7) * 0.2f - 0.6f;    // a Tornado's way is its target's subtile's: not one aim alone
            run(1, ready ? std::vector<Order>{ { druid.id, cmd::UseSkill{ skill_id(name), 41.5f + off + (on_foe ? aim : 0), 40.5f, -1, false } } } : std::vector<Order>{});
            const auto& after = fight.monsters.front();
            struck.chilled = struck.chilled || after.chill_until > now;
            struck.stunned = struck.stunned || after.stunned_until > now;
            for (const auto& member : world.players) assert(member->pmode != kModeGH && life(*member) == max_life(*member));
        }
        struck.damage = kLife - fight.monsters.front().hit_points;
        std::printf("%s: %lld, chilled %d, stunned %d\n", name, static_cast<long long>(struck.damage), int(struck.chilled), int(struck.stunned));
        foes.clear();
        fight.monsters.clear();
        run(60);
        return struck;
    };
    druid.pets.clear();
    necromancer.pets.clear();
    sorceress.merc.reset();
    assert(struck_by("Eruption", 3.f, true).damage > 0);
    const auto twisted = struck_by("Twister", 1.f, true);
    assert(twisted.damage > 0 && twisted.stunned && !twisted.chilled);
    assert(struck_by("Tornado", 1.f, true).damage > 0);
    const auto stormed = struck_by("Hurricane", 1.f, false);
    assert(stormed.damage > 0 && stormed.chilled && !stormed.stunned);

    // His kill gives everyone in the party its experience.
    {
        const auto type = std::size_t(std::ranges::find(data->monsters.types, "goatman2", &d2d::rules::MonType::id) - data->monsters.types.begin());
        d2d::rules::Rng spawn{ 0x5eed };
        fight.monsters.push_back(make_monster(*data, int(type), 42.5f, 40.5f, spawn, 0));
        fight.monsters.front().id = 900001;
        fight.monsters.front().hit_points = 1;
        std::vector<std::int64_t> had;
        for (const auto& member : world.players) had.push_back(member->character.stats.get(d2d::d2s::kExp));
        foes = fight.monsters;                                    // kept: run() clears a scene of none
        cast(druid, "Hurricane", 41.5f, 40.5f, -1, 60);
        assert(!fight.monsters.front().alive());
        for (std::size_t i = 0; i < world.players.size(); ++i) assert(world.players[i]->character.stats.get(d2d::d2s::kExp) > had[i]);
        foes.clear();
        run(300);
    }

    std::puts("OK: a Druid's skills in the party");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_druid_skills: %s\n", error.what());
    return 1;
}
