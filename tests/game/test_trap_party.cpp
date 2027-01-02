// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// A following Assassin's traps, blast, disciplines and Shadow among the party's others, with another hero after her:
// her traps strike the monster and no ally, each owner has five of its own and the oldest goes for a sixth, the whole
// party has the kill's experience, Fade and Burst of Speed put each other out and leave Battle Orders. Needs the game data.

#include <ai.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;
using namespace d2d::d2s;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    set_map_seed(*data, seed, 0);
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    const auto skill = [&](std::string_view name) { return data->skills.by_name.at(std::string(name)); };
    const auto& ids = data->skills.class_ids[std::size_t(kAssassin)];
    // Every Assassin skill the test casts, at ten points.
    const auto make = [&](int cls, const char* name) {
        d2d::rules::Rng rng(seed);
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        character.stats.values[kMaxLife] = character.stats.values[kLife] = 900 << 8;
        character.stats.values[kMaxMana] = character.stats.values[kMana] = 900 << 8;
        if (cls == kAssassin)
            for (const auto name_of : { std::string_view("Fire Trauma"), std::string_view("Shock Field"), std::string_view("Charged Bolt Sentry"), std::string_view("Wake of Fire Sentry"),
                                        std::string_view("Lightning Sentry"), std::string_view("Inferno Sentry"), std::string_view("Death Sentry"), std::string_view("Mind Blast"),
                                        std::string_view("Fade"), std::string_view("Quickness"), std::string_view("Shadow Master") })
                character.stats.skills[std::size_t(std::ranges::find(ids, skill(name_of)) - ids.begin())] = 10;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    World world(&*data, -1, -1);
    world.enter(make(kSorceress, "Leader"));
    world.join(make(kAssassin, "Vex")).offline_follower = true;
    world.join(make(kNecromancer, "Nox")).offline_follower = true;
    world.join(make(kAssassin, "Vix")).offline_follower = true;
    world.act_as(world.lead());
    world.level = &open;
    world.fight.enter(&open);
    auto& vex = *world.players[1];
    auto& nox = *world.players[2];
    auto& vix = *world.players[3];
    const auto place = [](World::Player& member, float spot_x, float spot_y) {
        member.player.x = member.target_x = member.player.goal_x = spot_x;
        member.player.y = member.target_y = member.player.goal_y = spot_y;
        member.player.walking = false;
        member.player.path.clear();
    };
    d2d::rules::Rng rng(seed);
    std::uint32_t now = 3000 * kTickMs;
    const auto run = [&](int ticks, std::vector<Order> orders = {}) {
        for (int tick = 0; tick < ticks; ++tick, orders.clear()) {
            std::erase_if(world.fight.monsters, [](const Monster& monster) { return monster.id < 900000; });
            now += kTickMs;
            world.tick(orders, now, now - kTickMs);
            std::ranges::fill(open.walk, std::uint16_t(0));
        }
    };
    const auto cast = [&](World::Player& caster, std::string_view name, float spot_x, float spot_y) {
        caster.character.stats.values[kMana] = 900 << 8;
        run(20, { { caster.id, cmd::UseSkill{ skill(name), spot_x, spot_y, -1, true } } });
    };
    // One that stands and never dies in the middle of the leader, Nox and three skeletons of his.
    const auto put = [&](const char* kind, int life) {
        world.fight.monsters.clear();
        auto foe = make_monster(*data, data->monsters.by_id.at(kind), 43.5f, 40.5f, rng, 0);
        foe.id = 900000;
        foe.hit_points = foe.stats.hit_points = life;
        foe.stun_until = foe.stunned_until = now + 10000000;
        world.fight.monsters.push_back(std::move(foe));
    };
    const auto foe = [&]() -> Monster& { return *std::ranges::find(world.fight.monsters, 900000, &Monster::id); };
    constexpr int life = 1000000;
    for (const auto name : { std::string_view("Fire Trauma"), std::string_view("Shock Field"), std::string_view("Charged Bolt Sentry"), std::string_view("Wake of Fire Sentry"),
                             std::string_view("Lightning Sentry"), std::string_view("Inferno Sentry"), std::string_view("Death Sentry"), std::string_view("Mind Blast") }) {
        place(world.lead(), 42.9f, 40.9f);
        place(vex, 40.5f, 40.5f);
        place(nox, 44.1f, 40.5f);
        place(vix, 43.5f, 39.9f);
        vex.pets.clear();
        nox.pets.clear();
        world.act_as(nox);
        const auto& raise = *data->skills.get(skill("Raise Skeleton"));
        for (int number = 0; number < 3; ++number)
            world.fight.summon_one(raise, data->monsters.row(raise.summon), 5, world.fight.calc_env(), 43.1f + 0.4f * float(number), 41.3f, now);
        const int bones = nox.pets.front().monster.hit_points;
        world.act_as(world.lead());
        put("zombie1", life);
        for (const auto& member : world.players) member->character.stats.values[kLife] = 900 << 8;
        long long struck = 0;
        for (int casts = 0; casts < 3; ++casts) {                       // the skeletons' own blows held off: the life the skill took
            for (auto& pet : nox.pets) pet.idle = true;
            cast(vex, name, 43.5f, 40.5f);
            foe().stun_until = foe().stunned_until = now + 10000000;     // Mind Blast's own stun is shorter: it woke and struck Nox
            run(60);
            struck = life - foe().hit_points;
        }
        std::printf("%s: %lld off the monster\n", std::string(name).c_str(), struck);
        assert(struck > 0);
        for (const auto& member : world.players) assert(member->character.stats.values[kLife] == 900 << 8 && !member->ghost);
        for (const auto& pet : nox.pets) assert(pet.monster.hit_points == bones);
    }
    // The kill is the party's: the experience shared by level (FUN_0057e5a0), all four about it.
    nox.pets.clear();
    vex.pets.clear();
    put("goatman2", 1);
    std::vector<std::int64_t> had;
    for (const auto& member : world.players) had.push_back(std::int64_t(member->character.stats.values[kExp]));
    cast(vex, "Lightning Sentry", 43.5f, 40.5f);
    run(100);
    assert(!foe().alive());
    for (std::size_t each = 0; each < had.size(); ++each) assert(std::int64_t(world.players[each]->character.stats.values[kExp]) > had[each]);
    // Two Assassins: five each, the oldest of her own gone for a sixth.
    world.fight.monsters.clear();
    vex.pets.clear();
    place(vex, 40.5f, 40.5f);
    place(vix, 40.5f, 43.5f);
    for (int number = 0; number < 6; ++number) {
        cast(vex, "Wake of Fire Sentry", 41.5f + 0.6f * float(number), 40.5f);
        cast(vix, "Lightning Sentry", 41.5f + 0.6f * float(number), 43.5f);
    }
    // The oldest makes room by dying (Fight::drop_pet), and that plays out before it's gone.
    for (auto* owner : { &vex, &vix }) std::erase_if(owner->pets, [](const auto& pet) { return !pet.monster.alive(); });
    assert(vex.pets.size() == 5 && vix.pets.size() == 5);
    for (auto* owner : { &vex, &vix })
        assert(std::ranges::all_of(owner->pets, [](const auto& pet) { return pet.monster.alive() && pet.monster.unit.x > 41.8f; }));
    // Nobody about: they stand and wait, their shots unspent.
    run(200);
    assert(vex.pets.size() == 5 && std::ranges::all_of(vex.pets, [](const auto& pet) { return pet.ctrl[1] == pet.shots; }));
    // Fade and Burst of Speed (States.txt group), and Battle Orders through both.
    const int orders = skill("Battle Orders");
    vex.self_states = { { orders, 5, now + 600000 } };
    const auto has = [&](int id) { return std::ranges::any_of(vex.self_states, [&](const auto& state) { return state.skill == id && now < state.until; }); };
    for (const auto& [name, other] : { std::pair{ std::string_view("Fade"), std::string_view("Quickness") }, std::pair{ std::string_view("Quickness"), std::string_view("Fade") },
                                       std::pair{ std::string_view("Fade"), std::string_view("Quickness") } }) {
        cast(vex, name, 40.5f, 40.5f);
        run(10);
        assert(has(skill(name)) && !has(skill(other)) && has(orders));
    }
    // Her Shadow is hers, beside her traps, and fights.
    vex.pets.clear();
    put("zombie1", life);
    cast(vex, "Shadow Master", 41.5f, 41.f);
    run(500);
    assert(vex.pets.size() == 1 && vex.pets.front().mirror && vex.pets.front().monster.alive() && foe().hit_points < life);
    std::printf("test_trap_party: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_trap_party: %s\n", error.what());
    return 1;
}
