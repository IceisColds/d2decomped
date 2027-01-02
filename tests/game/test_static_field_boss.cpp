// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A Sorceress opens on a boss with Static Field: a quarter of the life it has left
// a cast. She steps in for it when she's whole, and goes back to her own spells
// once it's down to two fifths. Not at an ordinary monster.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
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
    const int field = data->skills.by_name.at("Static Field");
    const auto& ids = data->skills.class_ids[std::size_t(d2d::d2s::kSorceress)];
    const auto index = std::size_t(std::ranges::find(ids, field) - ids.begin());
    assert(index < ids.size());
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kSorceress, "Hero"));
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    const std::uint32_t now = 3000 * kTickMs;
    world.tick({}, now, now - kTickMs);
    auto& hero = world.lead();
    auto& stats = hero.character.stats;
    using d2d::rules::Boss;
    // What she does about one monster that far off, at that much of its life and hers.
    const auto decide = [&](Boss boss, float distance, int life, int own_life) {
        world.fight.monsters.clear();
        auto& foe = world.fight.monsters.emplace_back();
        foe.type = data->monsters.by_id.at("fallen1");
        foe.id = 1000;
        foe.boss = boss;
        foe.stats.hit_points = 10000;
        foe.hit_points = 100 * life;
        foe.mode = "NU";
        foe.unit.x = 40.f + distance;
        foe.unit.y = 40.f;
        hero.player.x = hero.target_x = hero.player.goal_x = 40.f;
        hero.player.y = hero.target_y = hero.player.goal_y = 40.f;
        stats.values[d2d::d2s::kMaxLife] = 100 << 8;
        stats.values[d2d::d2s::kLife] = own_life << 8;
        stats.values[d2d::d2s::kMana] = stats.values[d2d::d2s::kMaxMana] = 200 << 8;
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        fighter.tick();
        const bool engaged = fighter.fight(world, walker, commands, 12.f);
        assert(engaged);
        return commands;
    };
    const auto steps = [](const std::vector<Command>& commands) {
        return std::ranges::any_of(commands, [](const Command& command) { return std::holds_alternative<cmd::Move>(command); });
    };
    stats.skills[index] = 6;                       // reaches two cells
    assert(casts(decide(Boss::superunique, 1.5f, 100, 100), field));
    assert(casts(decide(Boss::unique, 1.5f, 50, 100), field));
    assert(!casts(decide(Boss::none, 1.5f, 100, 100), field));
    assert(!casts(decide(Boss::unique, 1.5f, 40, 100), field));
    // Further off she steps in, but not hurt.
    const auto far_off = decide(Boss::superunique, 4.f, 100, 100);
    assert(steps(far_off) && !casts(far_off, field));
    assert(!steps(decide(Boss::superunique, 4.f, 100, 60)));
    // A point or two reaches no further than a monster's arm.
    stats.skills[index] = 1;
    assert(!casts(decide(Boss::superunique, 0.7f, 100, 100), field));
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_static_field_boss: %s\n", error.what());
    return 1;
}
