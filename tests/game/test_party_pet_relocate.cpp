// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// A warp on a shared screen moves the other players with the mover (World::bring_party), and each one's pets go by
// their PetType as the mover's do (FUN_005754b0 for each player moved, rules::relocated_pet): a companion's skeleton
// (warp) comes along, its Hydra (range, another level) is freed. Needs the game data; SKIPs without it.

#include <character.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <fight.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <rules.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <utility>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* mpq_dir = std::getenv("D2_MPQ_DIR");
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    if (!mpq_dir || !fs::exists(fs::path(mpq_dir) / "d2data.mpq")) { std::puts("SKIP: no d2data.mpq (D2_MPQ_DIR)"); return D2D_TEST_SKIPPED; }
    auto loaded = load_game_data(mpq_dir, patch ? fs::path(patch) : fs::path{}, 0x1234);
    if (!loaded || !loaded->patched) { std::puts("SKIP: needs the 1.14d data (D2_PATCH_INSTALLER)"); return D2D_TEST_SKIPPED; }
    const auto& data = *loaded;
    d2d::rules::Rng rng{ 7 };
    Character character;
    auto made = new_character(data, d2d::d2s::kNecromancer, "Mover", false, true, rng);
    character.name = "Mover";
    character.header = made.header;
    character.stats = made.stats;
    character.items = made.items;
    character.panel = panel_stats(data, character.header, character.items, character.stats);
    auto world = std::make_unique<World>(&data, -1, -1);
    world->enter(character);
    auto companion_character = std::move(character);
    companion_character.name = "Companion";
    auto& companion = world->join(companion_character);
    const auto* moor = data.level(d2d::rules::level_ids::kBloodMoor);
    const auto* plains = data.level(d2d::rules::level_ids::kColdPlains);
    assert(moor && plains);
    world->arrive(moor, float(moor->ds1.width()) / 2, float(moor->ds1.height()) / 2, "a test");
    assert(world->level == moor);

    const auto& raise = *data.skills.get(data.skills.by_name.at("Raise Skeleton"));
    const auto& hydra = *data.skills.get(data.skills.by_name.at("Hydra"));
    const auto& bear = *data.skills.get(data.skills.by_name.at("Summon Grizzly"));
    const auto& sage = *data.skills.get(data.skills.by_name.at("Oak Sage"));
    Fight::Hero& mover = *world->actor;
    world->act_as(companion);
    world->fight.skill_level = [&](int id) { return id == raise.id || id == hydra.id || id == bear.id || id == sage.id ? 1 : 0; };
    world->fight.skill_base = world->fight.skill_level;
    const auto env = world->fight.calc_env();
    world->fight.summon_one(raise, data.monsters.row(raise.summon), 1, env, companion.player.x + 1, companion.player.y, 40000);
    world->fight.summon_one(hydra, data.monsters.row(hydra.summon), 1, env, companion.player.x, companion.player.y + 1, 40000);
    world->fight.summon_one(bear, data.monsters.row(bear.summon), 1, env, companion.player.x - 1, companion.player.y, 40000);
    world->fight.summon_one(sage, data.monsters.row(sage.summon), 1, env, companion.player.x, companion.player.y - 1, 40000);
    assert(companion.pets.size() == 4);
    world->act_as(static_cast<World::Player&>(mover));
    auto& walker = companion.pets.front().monster;                // the skeleton, caught on its way somewhere
    walker.mode = "WL"; walker.unit.walking = true;
    walker.unit.path = { { float(walker.unit.x) + 3, float(walker.unit.y) } };

    world->arrive(plains, float(plains->ds1.width()) / 2, float(plains->ds1.height()) / 2, "a test");
    const auto kept = [&](const Fight::Pet& pet, int skill) { return pet.skill == skill; };
    const bool skeleton = std::ranges::any_of(companion.pets, [&](const Fight::Pet& pet) { return kept(pet, raise.id) && pet.where == plains; });
    const bool hydra_kept = std::ranges::any_of(companion.pets, [&](const Fight::Pet& pet) { return kept(pet, hydra.id); });
    std::printf("the companion's skeleton came along %d, its Hydra kept %d\n", int(skeleton), int(hydra_kept));
    assert(skeleton && !hydra_kept);
    // A Druid's bear and spirit too.
    for (const int summon : { bear.id, sage.id })
        assert(std::ranges::any_of(companion.pets, [&](const Fight::Pet& pet) { return kept(pet, summon) && pet.where == plains && pet.monster.alive(); }));
    const auto& raised = companion.pets.front().monster;          // on its owner's own spot, no path left (FUN_00574cc0)
    assert(raised.unit.x.subtile() == companion.player.x.subtile() && raised.unit.y.subtile() == companion.player.y.subtile() && raised.unit.path.empty());
    // It thinks again two frames on (FUN_00573780): left at its walk with no path it stood there for good.
    const float landed_x = raised.unit.x, landed_y = raised.unit.y;
    std::uint32_t now = 100000;
    for (int tick = 0; tick < 250; ++tick, now += kTickMs) {
        if (tick == 5) {
            const auto [spot_x, spot_y] = plains->nearest_free(landed_x + 6, landed_y);
            companion.player.x = spot_x; companion.player.y = spot_y;
            companion.target_x = spot_x; companion.target_y = spot_y;
        }
        world->fight.monsters.clear();
        world->tick({}, now + kTickMs, now);
    }
    const auto& after = companion.pets.front().monster.unit;
    const float went = std::hypot(float(after.x) - landed_x, float(after.y) - landed_y);
    std::printf("the skeleton moved under way went %.1f cells after its owner\n", double(went));
    std::fflush(stdout);
    assert(went > 1.f);
    std::puts("OK: a companion's pets go by their PetType on a shared-screen warp (FUN_005754b0)");
    return 0;
} catch (const std::exception& error) {
    std::printf("test_party_pet_relocate: %s\n", error.what());
    return 1;
}
