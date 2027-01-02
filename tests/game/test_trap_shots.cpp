// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// How fast a sentry shoots. Its think (FUN_005ea3d0, FUN_005ea980) drops its pending thinks (0x5ea4a7) and plays its
// Skill1's mode: seq_chargesentry (MonSeq.txt, 15 rows a frame each, the do on the third) or Wake of Fire's S2 (2
// frames). The mode's end (FUN_005a8030) stands it, whose start (FUN_005a73e0) files the next think MonStats aidel
// (15) frames on: a shot every 30 frames, Wake of Fire's every 17. Needs the game data.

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
#include <utility>
#include <vector>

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
    // The frames its shots start on, from the frame it's laid, and the first missile's.
    struct Shots { std::vector<int> started; int first_missile = -1, gone = -1; };
    const auto watch = [&](const char* name) {
        const auto& skill = *data->skills.get(data->skills.by_name.at(name));
        fight.skill_level = fight.skill_base = [id = skill.id](int asked) { return asked == id ? 1 : 0; };
        actor->pets.clear();
        fight.missiles.clear();
        std::uint32_t now = 3000 * kTickMs;
        fight.summon(skill, 1, 40.5f, 40.5f, now);
        assert(actor->pets.size() == 1);
        Shots shots;
        int left = actor->pets.front().ctrl[1];
        for (int frame = 1; frame < 1000 && shots.gone < 0; ++frame) {
            auto foe = make_monster(*data, data->monsters.by_id.at("zombie1"), 42.5f, 40.5f, rng, 0);
            foe.id = 900000;
            foe.hit_points = foe.stats.hit_points = 100000;
            foe.stun_until = foe.stunned_until = now + 100000;
            fight.monsters.clear();
            fight.monsters.push_back(std::move(foe));
            now += kTickMs;
            world.tick({}, now, now - kTickMs);
            if (actor->pets.empty() || !actor->pets.front().monster.alive()) { shots.gone = frame; break; }
            if (!fight.missiles.empty() && shots.first_missile < 0) shots.first_missile = frame;
            if (actor->pets.front().ctrl[1] < left) { left = actor->pets.front().ctrl[1]; shots.started.push_back(frame); }
        }
        std::printf("%s: %zu shots, gone after %d frames, the first's missile %d frames in\n", name, shots.started.size(), shots.gone,
                    shots.started.empty() ? -1 : shots.first_missile - shots.started.front());
        return shots;
    };
    struct Row { const char* name; std::size_t shots; int every, wind_up; };
    for (const auto& [name, count, every, wind_up] : { Row{ "Charged Bolt Sentry", 5, 30, 2 }, Row{ "Wake of Fire Sentry", 5, 17, 1 }, Row{ "Lightning Sentry", 10, 30, 2 } }) {
        const auto shots = watch(name);
        assert(shots.started.size() == count);
        for (std::size_t shot = 1; shot < count; ++shot) assert(shots.started[shot] - shots.started[shot - 1] == every);
        assert(shots.first_missile - shots.started.front() == wind_up);
        assert(shots.gone >= shots.started.back() + every);
    }
    // The Death Sentry's lightning (Skill2, the same sequence): aip3 50 in 100 a think, else it stands aip2 (0).
    const auto shots = watch("Death Sentry");
    assert(shots.started.size() == 5);
    for (std::size_t shot = 1; shot < shots.started.size(); ++shot) assert(shots.started[shot] - shots.started[shot - 1] >= 30);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_trap_shots: %s\n", error.what());
    return 1;
}
