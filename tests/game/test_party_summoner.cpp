// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A Necromancer with points in Raise Skeleton (d2d's own: game.exe has no autopilot): he raises the dead till he has all
// he may, leaves Corpse Explosion the corpses beside the living, keeps a golem up, and the others go out to a crowd his
// skeletons hold. One with the point he was born with does none of it. While he levels he leaves the first kill to them:
// he curses what they fight, keeps his mana, and sets off Corpse Explosions, round corners too.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <fighter.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

namespace {

// Whether `commands` cast `skill`, at the unit `corpse` unless that's -1.
bool casts(const std::vector<Command>& commands, int skill, int corpse = -1) {
    return std::ranges::any_of(commands, [&](const Command& command) {
        const auto* use = std::get_if<cmd::UseSkill>(&command);
        return use && use->skill == skill && (corpse < 0 || use->unit == corpse); });
}

void place(World::Player& player, float spot_x, float spot_y) {
    player.player.x = player.target_x = player.player.goal_x = spot_x;
    player.player.y = player.target_y = player.player.goal_y = spot_y;
    player.player.walking = false;
    player.player.path.clear();
}

}  // namespace

int main() try {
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
        character.stats.values[d2d::d2s::kLevel] = 70;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kBarbarian, "Leader"));
    auto& nox = world.join(make(d2d::d2s::kNecromancer, "Nox"));
    auto& guard = world.join(make(d2d::d2s::kBarbarian, "Guard"));
    nox.offline_follower = guard.offline_follower = true;
    auto& leader = world.lead();
    auto& open = const_cast<Level&>(*data->level(d2d::rules::level_ids::kBloodMoor));      // the party's own, so they're all here
    world.level = &open;
    world.fight.enter(&open);
    std::uint32_t now = 3000 * kTickMs;
    const auto flat = [&] { std::ranges::fill(open.walk, std::uint16_t(0)); };      // rooms laid again put their walls back
    const auto run = [&](const std::vector<Order>& orders) {
        now += kTickMs;
        world.tick(orders, now, now - kTickMs);
        flat();
    };
    run({});
    const auto skill_id = [&](const char* name) { return data->skills.by_name.at(name); };
    const int raise = skill_id("Raise Skeleton"), blast = skill_id("Corpse Explosion"), golem = skill_id("Clay Golem");
    const auto learn = [&](int skill, int points) {
        const auto& ids = data->skills.class_ids[d2d::d2s::kNecromancer];
        nox.character.stats.skills[std::size_t(std::ranges::find(ids, skill) - ids.begin())] = std::uint8_t(points);
        nox.character.panel = panel_stats(*data, nox.character.header, nox.character.items, nox.character.stats);
    };
    const auto refill = [&] {
        for (auto& member : world.players) {
            auto& values = member->character.stats.values;
            values[d2d::d2s::kLife] = values[d2d::d2s::kMaxLife] = 2000 << 8;
            values[d2d::d2s::kMana] = values[d2d::d2s::kMaxMana] = 1000 << 8;
        }
    };
    const auto put = [&](int id, float spot_x, float spot_y, bool alive, const char* type = "fallen1") {
        auto& foe = world.fight.monsters.emplace_back(make_monster(*data, data->monsters.by_id.at(type), spot_x, spot_y, rng, 0));
        foe.id = id;
        if (alive) foe.hit_points = foe.stats.hit_points = 10000;
        else { foe.hit_points = 0; foe.mode = "DD"; }
    };
    const auto scene = [&] {
        refill();
        world.fight.monsters.clear();
        nox.pets.clear();
        place(leader, 40.f, 40.f);
        place(nox, 40.f, 41.f);
        place(guard, 41.f, 40.f);
    };
    // What one tick between fights, or in one, has him do.
    const auto between = [&] {
        d2d::autopilot::Fighter fighter;
        std::vector<Command> commands;
        world.act_as(nox);
        const bool raised = fighter.raise(world, commands);
        world.act_as(leader);
        assert(raised == casts(commands, raise));
        return commands;
    };
    const auto fighting = [&] {
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        world.act_as(nox);
        fighter.tick();
        const bool engaged = fighter.fight(world, walker, commands, 12.f);
        world.act_as(leader);
        assert(engaged);
        return commands;
    };
    const auto raised_more = [&](int count) {
        world.act_as(nox);
        const auto& row = *data->skills.get(raise);
        for (int number = 0; number < count; ++number)
            world.fight.summon_one(row, data->monsters.row(row.summon), 20, world.fight.calc_env(), 39.f, 42.f + 0.3f * float(number), now);
        world.act_as(leader);
    };
    const auto raised = [&](int count) {                                              // `count` skeletons of his about him
        raised_more(count);
        assert(std::ssize(nox.pets) == count);
    };

    // The point every Necromancer starts with raises nothing but in his first levels.
    learn(raise, 1);
    learn(blast, 1);
    scene();
    put(1000, 42.f, 41.f, false);
    assert(between().empty());
    nox.character.stats.values[d2d::d2s::kLevel] = 1;
    assert(casts(between(), raise, 1000));
    nox.character.stats.values[d2d::d2s::kLevel] = 70;
    learn(raise, 20);
    assert(casts(between(), raise, 1000));

    // The nearest corpse, one that's there to raise, till he has eight at 20 points, and with nobody on him.
    put(1001, 41.f, 42.f, false);
    assert(casts(between(), raise, 1001));
    world.fight.monsters.back().corpse_used = true;
    assert(casts(between(), raise, 1000));
    raised(7);
    assert(casts(between(), raise));
    nox.pets.clear();
    raised(8);
    assert(between().empty());
    nox.pets.clear();
    put(1002, 41.f, 41.f, true);
    assert(between().empty());

    // In a fight the corpse beside the living blows up, and one out of its reach becomes a skeleton.
    scene();
    raised(4);
    put(1000, 45.f, 41.f, true);
    put(1001, 45.5f, 41.f, false);
    assert(casts(fighting(), blast, 1001) && between().empty());
    nox.character.stats.values[d2d::d2s::kLevel] = 10;                                // as soon as he has it
    assert(casts(fighting(), blast, 1001));
    nox.character.stats.values[d2d::d2s::kLevel] = 70;
    // Never one the skill refuses, as what Baal leaves of his copy: he'd try it again and again, and shoot nothing.
    assert(!data->monsters.types[std::size_t(data->monsters.by_id.at("baalclone"))].corpse_sel);
    put(1002, 45.f, 41.5f, false, "baalclone");
    assert(casts(fighting(), blast, 1001));
    world.fight.monsters[1].corpse_used = true;
    assert(!casts(fighting(), blast));
    world.fight.monsters.pop_back();
    world.fight.monsters[1].corpse_used = false;
    put(1002, 40.f, 44.f, false);
    assert(casts(between(), raise, 1002));
    // With less than half of them he doesn't keep it back, once the blast isn't to be had.
    nox.pets.clear();
    world.fight.monsters.pop_back();
    learn(blast, 0);
    assert(casts(fighting(), raise, 1001));
    learn(blast, 1);

    // Alex's way for one who levels: his skeletons make the first corpse, and his mana is for the blasts.
    const int teeth = skill_id("Teeth"), amplify = skill_id("Amplify Damage"), spear = skill_id("Bone Spear");
    learn(teeth, 1);
    scene();
    put(1000, 45.f, 41.f, true);
    assert(casts(fighting(), teeth, 1000));                                           // nobody to do it for him
    raised(1);
    assert(casts(fighting(), teeth, 1000));
    raised_more(3);
    assert(!casts(fighting(), teeth));
    // They turn back to him six steps off: from seven, where he'd throw Teeth from, they never struck at all.
    const auto nears = [&](float away) {
        scene();
        raised(4);
        put(1000, 40.f + away, 41.f, true);
        const auto commands = fighting();
        return std::ranges::any_of(commands, [](const Command& command) { return std::holds_alternative<cmd::Move>(command); });
    };
    assert(nears(6.5f) && !nears(3.f));
    // Nor does he take them along, stepping back from what's near, while he's well.
    const auto backs = [&](int life) {
        scene();
        raised(4);
        nox.character.stats.values[d2d::d2s::kLife] = life << 8;
        put(1000, 41.8f, 41.f, true);
        nox.pets.front().monster.unit.x = 41.f;                                       // one of them is at it already
        nox.pets.front().monster.unit.y = 41.f;
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        world.act_as(nox);
        for (int tick = 0; tick < 250; ++tick) {
            fighter.tick();
            static_cast<void>(fighter.fight(world, walker, commands, 12.f));
        }
        world.act_as(leader);
        return std::ranges::any_of(commands, [](const Command& command) { return std::holds_alternative<cmd::Move>(command); });
    };
    assert(!backs(2000) && backs(1200));
    // In a corridor they stand behind him and can't pass him, while he can pass them: he goes back to the last of them,
    // unless one is ahead of him or strikes.
    const auto behind = [&](float first_x, const char* mode) -> std::optional<float> {
        scene();
        raised(4);
        put(1000, 41.8f, 41.f, true);
        for (int number = 0; number < 4; ++number) {
            auto& skeleton = nox.pets[std::size_t(number)].monster;
            skeleton.unit.x = number == 0 ? first_x : 39.5f - 0.8f * float(number);
            skeleton.unit.y = 41.f;
            skeleton.mode = number == 0 ? mode : "NU";
        }
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        world.act_as(nox);
        for (int tick = 0; tick < 60; ++tick) {
            fighter.tick();
            static_cast<void>(fighter.fight(world, walker, commands, 12.f));
        }
        world.act_as(leader);
        for (const auto& command : commands) if (const auto* walk = std::get_if<cmd::Move>(&command)) return walk->x;
        return std::nullopt;
    };
    // Across the void, as over a teleport pad, they can't come to him: he waits for them two seconds, no more, and calls
    // his golem where he is.
    const auto cut_off = [&](bool divided, bool beyond = false) {
        scene();
        raised(4);
        put(1000, 43.f, 41.f, true);
        for (auto& pet : nox.pets) {
            pet.monster.unit.x = 37.f;
            pet.monster.unit.y = 41.f;
            pet.monster.mode = "NU";
        }
        if (!divided) nox.pets.front().monster.unit.x = 42.f;
        if (divided) for (int down = 0; down < open.ds1.height() * 5; ++down) open.walk[std::size_t(down * open.ds1.width() * 5 + 38 * 5)] = 0x0001;
        if (beyond) for (int down = 0; down < open.ds1.height() * 5; ++down) open.walk[std::size_t(down * open.ds1.width() * 5 + 42 * 5)] = 0x0001;
        learn(golem, 1);
        const auto& row = *data->skills.get(golem);
        world.act_as(nox);
        world.fight.summon_one(row, data->monsters.row(row.summon), 1, world.fight.calc_env(), 37.f, 42.f, now);
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        int threw = -1, called = -1;
        for (int tick = 0; tick < 200; ++tick) {
            std::vector<Command> commands;
            fighter.tick();
            if (fighter.buff(world, commands, true)) { if (casts(commands, golem) && called < 0) called = tick; continue; }
            static_cast<void>(fighter.fight(world, walker, commands, 12.f));
            if (threw < 0 && casts(commands, teeth)) threw = tick;
        }
        world.act_as(leader);
        learn(golem, 0);
        flat();
        std::printf("divided %d: he throws at tick %d, calls a golem at %d\n", int(divided), threw, called);
        return std::pair{ threw, called };
    };
    const auto alone = cut_off(true), together = cut_off(false);
    assert(alone.first > 40 && alone.first < 100 && alone.second > 40 && together.first < 0 && together.second < 0);
    assert(cut_off(true, true).first < 0);                                            // and what's across it from him he leaves
    const auto last = behind(39.5f, "NU");
    assert(last && std::abs(*last - 37.1f) < 0.05f);
    assert(!behind(41.2f, "NU") && !behind(39.5f, "A1"));
    scene();
    raised(4);
    put(1000, 45.f, 41.f, true);
    learn(amplify, 1);
    assert(casts(fighting(), amplify, 1000));                                         // one alone is worth it to them
    put(1001, 45.5f, 41.f, false, "zombie3");
    assert(casts(fighting(), blast, 1001));                                           // and a corpse beside it, more
    world.fight.monsters.pop_back();
    learn(spear, 1);
    assert(!casts(fighting(), amplify) && casts(fighting(), spear, 1000));
    learn(spear, 0);
    learn(amplify, 0);
    // With mana for one blast, where he'd wait for three.
    put(1001, 45.5f, 41.f, false, "zombie3");
    nox.character.stats.values[d2d::d2s::kMana] = 20 << 8;
    assert(casts(fighting(), blast, 1001));
    // Skills.txt asks no line of sight for it (lineofsight 0): a corpse behind a wall will do.
    scene();
    raised(4);
    put(1000, 40.f, 44.f, true);
    put(1001, 45.f, 41.f, true);
    put(1002, 45.5f, 41.f, false, "zombie3");
    assert(casts(fighting(), blast, 1002));
    for (int down = 0; down < open.ds1.height() * 5; ++down) open.walk[std::size_t(down * open.ds1.width() * 5 + 43 * 5)] = 0x0804;
    assert(open.blocked(43.1f, 41.f, 0x0804));
    assert(casts(fighting(), blast, 1002));
    flat();
    learn(teeth, 0);

    // A golem as soon as there's none, not by the clock.
    learn(golem, 1);
    scene();
    world.act_as(nox);
    {
        d2d::autopilot::Fighter fighter;
        std::vector<Command> commands;
        assert(fighter.buff(world, commands, false) && casts(commands, golem));
        const auto& row = *data->skills.get(golem);
        world.fight.summon_one(row, data->monsters.row(row.summon), 1, world.fight.calc_env(), 39.f, 41.f, now);
        for (int tick = 0; tick < 200 * 25; ++tick) fighter.tick();
        commands.clear();
        assert(!fighter.buff(world, commands, false));
        nox.pets.clear();
        assert(fighter.buff(world, commands, false) && casts(commands, golem));
    }
    world.act_as(leader);
    learn(golem, 0);

    // The engine's side for a follower: his own Brain raises one, it stands beside him and it follows him when the party moves on.
    scene();
    put(1000, 42.f, 42.f, false);
    d2d::autopilot::Brain brain;
    for (int tick = 0; tick < 100 && nox.pets.empty(); ++tick) {
        std::vector<Order> orders;
        brain.assist(world, nox, orders);
        run(orders);
    }
    assert(nox.pets.size() == 1 && nox.pets.front().skill == raise);
    refill();
    place(leader, 52.f, 40.f);
    for (int tick = 0; tick < 250; ++tick) {
        std::vector<Order> orders;
        std::erase_if(world.fight.monsters, [](const Monster& foe) { return foe.alive(); });
        brain.assist(world, nox, orders);
        run(orders);
    }
    assert(nox.pets.size() == 1);
    const auto& skeleton = nox.pets.front().monster.unit;
    std::printf("the skeleton follows him, %.1f cells off\n", double(std::hypot(skeleton.x - nox.player.x, skeleton.y - nox.player.y)));
    assert(nox.player.x > 47.f && std::hypot(skeleton.x - nox.player.x, skeleton.y - nox.player.y) < 5.f);

    // From Nightmare on the others wait for a crowd to come to them, but not while four skeletons hold it.
    leader.character.header.difficulty = { 0, 0x80, 0 };
    const auto goes = [&](int skeletons) {
        scene();
        raised(skeletons);
        for (int number = 0; number < 6; ++number) put(1000 + number, 46.f, 38.f + float(number) * 0.5f, true);
        d2d::autopilot::Brain guards;
        std::vector<Order> orders;
        for (int tick = 0; tick < 6; ++tick) guards.assist(world, guard, orders);
        return std::ranges::any_of(orders, [&](const Order& order) {
            const auto* move = std::get_if<cmd::Move>(&order.command);
            return std::holds_alternative<cmd::UseSkill>(order.command) || (move && move->x > 42.f); });
    };
    assert(!goes(0) && !goes(3) && goes(4));
    std::printf("test_party_summoner: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_summoner: %s\n", error.what());
    return 1;
}
