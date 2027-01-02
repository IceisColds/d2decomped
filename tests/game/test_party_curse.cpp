// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A Necromancer curses a pack or a boss with Amplify Damage, once till it runs out,
// and keeps its mana for its spells. One monster alone isn't worth it. In Hell the curse is Decrepify, which its
// endgame build learns; alone with skeletons it's for an act's boss too, and he starts with it there.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <quests.hpp>
#include <uniques.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

namespace {

// Whether `commands` cast `skill`.
bool casts(const std::vector<Command>& commands, int skill) {
    return std::ranges::any_of(commands, [skill](const Command& command) {
        const auto* use = std::get_if<cmd::UseSkill>(&command);
        return use && use->skill == skill; });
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
        character.items = std::move(fresh.items);
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    const int amplify = data->skills.by_name.at("Amplify Damage");
    const auto& ids = data->skills.class_ids[std::size_t(d2d::d2s::kNecromancer)];
    const auto index = std::size_t(std::ranges::find(ids, amplify) - ids.begin());
    assert(index < ids.size());
    // The leveling build learns it.
    const auto plan = d2d::autopilot::skill_plan(d2d::d2s::kNecromancer, false);
    assert(std::ranges::any_of(plan, [](const auto& step) { return step.name == "Amplify Damage" && step.want >= 1; }));

    const int decrepify = data->skills.by_name.at("Decrepify");
    const auto slow_index = std::size_t(std::ranges::find(ids, decrepify) - ids.begin());
    const auto late_plan = d2d::autopilot::skill_plan(d2d::d2s::kNecromancer, true);
    const bool slows = std::ranges::any_of(late_plan, [](const auto& step) { return step.name == "Decrepify" && step.want >= 1; });
    assert(slows && slow_index < ids.size());

    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kNecromancer, "Hero"));
    // Alone in Nightmare his points go to Bone Spear and none waits for skeletons; in Normal, or with company, to those.
    const auto spent = [&](int difficulty) {
        auto snap = d2d::autopilot::snapshot_from(world);
        snap.level = 50;
        snap.difficulty = difficulty;
        snap.skill_points = 55;
        snap.skills.fill(0);
        for (int next = d2d::autopilot::next_skill_index(snap, true); next >= 0; next = d2d::autopilot::next_skill_index(snap, true)) {
            ++snap.skills[std::size_t(next)];
            --snap.skill_points;
        }
        const auto points = [&](const char* name) { return int(snap.skills[std::size_t(std::ranges::find(ids, data->skills.by_name.at(name)) - ids.begin())]); };
        assert(d2d::autopilot::misspent_points(snap) == 0 && !d2d::autopilot::behind_plan(snap));
        return std::pair{ points("Bone Spear"), points("Raise Skeleton") };
    };
    assert(spent(1).first == 20 && spent(1).second <= 1 && spent(0).second == 20);
    {
        auto snap = d2d::autopilot::snapshot_from(world);
        snap.difficulty = 1;
        const auto raise = std::size_t(std::ranges::find(ids, data->skills.by_name.at("Raise Skeleton")) - ids.begin());
        snap.skills[raise] = 20;
        assert(d2d::autopilot::misspent_points(snap) >= 8);              // a reset is worth it
        snap.difficulty = 0;
        assert(d2d::autopilot::misspent_points(snap) == 0);
    }
    // Back in Normal, its Baal dead, he stays with bone: no reset to skeletons there.
    auto& normal = world.lead().character.header.quests[0];
    const auto before = normal;
    d2d::rules::quest::set(normal, d2d::rules::EveQuest::kQuest, 0);
    assert(spent(0).first == 20 && spent(0).second <= 1);
    normal = before;
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    const std::uint32_t now = 3000 * kTickMs;
    world.tick({}, now, now - kTickMs);
    auto& hero = world.lead();
    auto& stats = hero.character.stats;
    stats.skills[index] = 1;
    stats.values[d2d::d2s::kMana] = stats.values[d2d::d2s::kMaxMana] = 200 << 8;
    const auto stand = [&](int count, d2d::rules::Boss boss) {
        world.fight.monsters.clear();
        for (int number = 0; number < count; ++number) {
            auto& foe = world.fight.monsters.emplace_back();
            foe.type = data->monsters.by_id.at("fallen1");
            foe.id = 1000 + number;
            foe.boss = boss;
            foe.hit_points = foe.stats.hit_points = 10000;
            foe.mode = "NU";
            foe.unit.x = 45.f;
            foe.unit.y = 40.f + float(number) * 0.4f;
        }
        hero.player.x = hero.target_x = hero.player.goal_x = 40.f;
        hero.player.y = hero.target_y = hero.player.goal_y = 40.f;
    };
    int curse = amplify;
    const auto curses = [&](d2d::autopilot::Fighter& fighter) {
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        fighter.tick();
        const bool engaged = fighter.fight(world, walker, commands, 10.f);
        assert(engaged);
        return casts(commands, curse);
    };
    const auto first = [&] { d2d::autopilot::Fighter fighter; return curses(fighter); };
    using d2d::rules::Boss;
    stand(3, Boss::none);
    assert(first());
    stand(1, Boss::none);
    assert(!first());
    stand(1, Boss::superunique);
    assert(first());
    // Not again at once, and not on what's cursed already.
    stand(3, Boss::none);
    d2d::autopilot::Fighter fighter;
    assert(curses(fighter));
    assert(!curses(fighter));
    for (auto& foe : world.fight.monsters) { foe.curse.skill = amplify; foe.curse.level = 1; foe.curse.until = world.now + 4000; }
    assert(!first());
    for (auto& foe : world.fight.monsters) foe.curse.until = world.now;
    assert(first());
    stats.values[d2d::d2s::kMana] = 8 << 8;
    assert(!first());
    stats.values[d2d::d2s::kMana] = 200 << 8;
    stats.skills[index] = 0;
    assert(!first());
    // Decrepify only in Hell, and only that one there.
    stats.skills[index] = stats.skills[slow_index] = 1;
    curse = decrepify;
    const bool early = first();
    hero.character.header.difficulty = { 0, 0, 0x80 };
    const bool in_hell = first();
    curse = amplify;
    const bool both = first();
    assert(hero.character.header.active_difficulty() == 2 && !early && in_hell && !both);
    // Diablo among others, in Normal.
    hero.character.header.difficulty = { 0x80, 0, 0 };
    stand(4, Boss::none);
    world.fight.monsters.back().type = d2d::rules::TerrorQuest::kDiablo;
    const auto raise = std::size_t(std::ranges::find(ids, data->skills.by_name.at("Raise Skeleton")) - ids.begin());
    stats.skills[raise] = 1;
    stats.values[d2d::d2s::kLevel] = 24;                            // a summoner by his points, no beginner
    curse = decrepify;
    const bool few = first();
    stats.skills[raise] = 10;
    d2d::autopilot::Fighter duel;
    const bool slowed = curses(duel);
    curse = amplify;
    const bool amplified = first();
    std::printf("Decrepify on Diablo with one point in skeletons %d, with ten %d; Amplify Damage then %d\n", int(few), int(slowed), int(amplified));
    std::fflush(stdout);
    assert(!few && slowed && !amplified);
    world.fight.monsters.back().type = data->monsters.by_id.at("fallen1");
    assert(first());
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_curse: %s\n", error.what());
    return 1;
}
