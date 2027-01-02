// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// A Death Sentry's corpses (FUN_005ea980): FUN_0056e390 looks within 10 subtiles of its foe, not of itself (0x5eaa0c),
// and the corpse goes up when it lies nearer the foe than half of Skill1's Param3 + (level - 1) x Param4 (0x5eaa2d).
// Its shots are Skill1's calc4 (FUN_005ea2b0): 5 and one more for every third Fire Trauma point. Needs the game data.

#include <ai.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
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

namespace fs = std::filesystem;
using namespace d2d::game;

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
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kAssassin, "Trapper", false, true, rng);
    Character character;
    character.name = "Trapper";
    character.character_class = d2d::d2s::kAssassin;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    World world(&*data, -1, -1);
    world.enter(character);
    world.level = &open;
    world.fight.enter(&open);
    auto& fight = world.fight;
    auto* actor = world.actor;
    actor->player.x = actor->target_x = 40.5f;
    actor->player.y = actor->target_y = 47.5f;
    const auto& skill = *data->skills.get(data->skills.by_name.at("Death Sentry"));
    const int trauma = data->skills.by_name.at("Fire Trauma");
    const auto lay = [&](int level, int trauma_points, std::uint32_t now) {
        fight.skill_level = fight.skill_base = [&, level, trauma_points](int asked) { return asked == skill.id ? level : asked == trauma ? trauma_points : 0; };
        actor->pets.clear();
        fight.missiles.clear();
        fight.summon(skill, level, 40.5f, 40.5f, now);
        assert(actor->pets.size() == 1);
    };
    // Whether a corpse `off` subtiles past a foe 3 cells from the sentry goes up before its shots are spent.
    const auto blown = [&](int level, int off) {
        std::uint32_t now = 3000 * kTickMs;
        lay(level, 0, now);
        fight.monsters.clear();
        auto foe = make_monster(*data, data->monsters.by_id.at("zombie1"), 43.5f, 40.5f, rng, 0);
        foe.id = 900000;
        auto dead = make_monster(*data, data->monsters.by_id.at("goatman2"), 43.5f + float(off) / 5, 40.5f, rng, 0);
        dead.id = 900001;
        dead.hit_points = 0;
        dead.mode = "DD";
        fight.monsters.push_back(std::move(foe));
        fight.monsters.push_back(std::move(dead));
        for (int frame = 1; frame < 1000 && !actor->pets.empty(); ++frame) {
            auto& standing = fight.monsters.front();
            standing.hit_points = standing.stats.hit_points = 100000;
            standing.stun_until = standing.stunned_until = now + 100000;
            now += kTickMs;
            world.tick({}, now, now - kTickMs);
            if (fight.monsters[1].corpse_used) return frame;
        }
        return -1;
    };
    // Level 1 reaches 10 / 2 subtiles, level 11 20 / 2; the distance takes the sizes off (FUN_006416d0).
    for (const auto& [level, off, goes] : { std::tuple{ 1, 3, true }, std::tuple{ 1, 8, false }, std::tuple{ 11, 8, true } }) {
        const int frame = blown(level, off);
        std::printf("level %d, a corpse %d subtiles past the foe: %s\n", level, off, frame < 0 ? "left" : "blown up");
        assert((frame >= 0) == goes);
    }
    for (const auto& [points, shots] : { std::pair{ 0, 5 }, std::pair{ 3, 6 }, std::pair{ 20, 11 } }) {
        lay(1, points, 3000 * kTickMs);
        std::printf("%d points in Fire Trauma: %d shots\n", points, actor->pets.front().ctrl[1]);
        assert(actor->pets.front().ctrl[1] == shots);
    }
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_death_sentry: %s\n", error.what());
    return 1;
}
