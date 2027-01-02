// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A long fight goes on while it gets somewhere (Fighter::fight). A monster that
// loses its life slowly but surely is fought to the end, one that hardly loses
// any is left after twenty seconds. In the Throne of Destruction five heroes
// left a Blood Lord with a twelfth of its life, all at once, and stood beside
// it for minutes while it healed.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

namespace {

void place(World::Player& player, float spot_x, float spot_y) {
    player.player.x = spot_x;
    player.player.y = spot_y;
    player.player.walking = false;
    player.player.path.clear();
    player.target_x = player.player.goal_x = spot_x;
    player.target_y = player.player.goal_y = spot_y;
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
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(4, "Fighter"));
    auto& leader = world.lead();
    world.act_as(leader);
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    const std::uint32_t now = 3000 * kTickMs;
    world.tick({}, now, now - kTickMs);
    world.act_as(leader);
    place(leader, 40.f, 40.f);
    using MonType = decltype(data->monsters.types)::value_type;
    const auto kind = std::ranges::find_if(data->monsters.types, [](const MonType& row) { return row.is_att && row.size == 1; });
    assert(kind != data->monsters.types.end());
    world.fight.monsters.clear();
    auto& foe = world.fight.monsters.emplace_back();
    foe.type = int(kind - data->monsters.types.begin());
    foe.id = 0x7ffff0;
    foe.stats.hit_points = 2400;
    foe.mode = "NU";
    foe.unit.x = 41.f;
    foe.unit.y = 40.f;

    // Whether it's still fought after 1,000 ticks, losing `points` of its 2,400 every ten.
    const auto fought_on = [&](int points) {
        world.fight.monsters[0].hit_points = 2400;
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        for (int tick = 1; tick <= 1000; ++tick) {
            if (tick % 10 == 0) world.fight.monsters[0].hit_points -= points;
            commands.clear();
            fighter.tick();
            static_cast<void>(fighter.fight(world, walker, commands, 10.f));
        }
        return !fighter.ignores(foe.id);
    };
    const bool losing = fought_on(20);
    const bool holding = fought_on(1);
    std::printf("losing its life: fought on %d; hardly losing any: fought on %d\n", int(losing), int(holding));
    assert(losing);
    assert(!holding);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_long_fight: %s\n", error.what());
    return 1;
}
