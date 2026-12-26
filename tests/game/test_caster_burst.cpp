// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A caster pressed by a pack and losing life fast steps out of it
// (Fighter::fight, d2d's own: game.exe has no autopilot). A Blessed Hammer
// Paladin at Mephisto stood 1.6 cells off with four round him, casting, and
// died inside two seconds from full life with heals left. With his life
// steady he stands among them and casts; losing a quarter of it in a second,
// he walks out to the open side, away from all three.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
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
#include <utility>
#include <variant>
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
    auto fresh = new_character(*data, 3, "Hammer", false, true, rng);
    Character character;
    character.name = "Hammer";
    character.character_class = 3;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = true;
    character.expansion = true;
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    auto& hero = world.lead();
    world.act_as(hero);

    const auto hammer = data->skills.by_name.find("Blessed Hammer");
    assert(hammer != data->skills.by_name.end());
    const auto& paladin = data->skills.class_ids[3];
    const auto slot = std::ranges::find(paladin, hammer->second);
    assert(slot != paladin.end());
    hero.character.stats.skills[std::size_t(slot - paladin.begin())] = 1;
    hero.character.stats.values[d2d::d2s::kMaxMana] = hero.character.stats.values[d2d::d2s::kMana] = 300 << 8;
    hero.character.stats.values[d2d::d2s::kMaxLife] = 500 << 8;

    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    std::uint32_t now = 3000 * kTickMs;
    world.tick({}, now, now - kTickMs);
    world.act_as(hero);
    place(hero, 40.f, 40.f);
    using MonType = decltype(data->monsters.types)::value_type;
    const auto kind = std::ranges::find_if(data->monsters.types, [](const MonType& row) { return row.is_att && row.size == 1; });
    assert(kind != data->monsters.types.end());
    world.fight.monsters.clear();
    for (const auto& [spot_x, spot_y] : { std::pair{ 38.8f, 40.f }, std::pair{ 40.f, 38.8f }, std::pair{ 40.f, 41.2f } }) {   // west, north, south
        auto& foe = world.fight.monsters.emplace_back();
        foe.type = int(kind - data->monsters.types.begin());
        foe.id = 0x7ffff0 + int(world.fight.monsters.size());
        foe.hit_points = foe.stats.hit_points = 100000;
        foe.mode = "NU";
        foe.stun_until = ~0u;
        foe.unit.x = spot_x;
        foe.unit.y = spot_y;
    }

    // Over 20 ticks, losing `loss` life a tick: whether he cast, and where he went (x 0: nowhere).
    const auto press = [&](int loss, bool& cast, float& went_x, float& went_y) {
        place(hero, 40.f, 40.f);
        hero.character.stats.values[d2d::d2s::kLife] = 500 << 8;
        cast = false;
        went_x = went_y = 0;
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        for (int tick = 0; tick < 20; ++tick) {
            fighter.tick();
            hero.character.stats.values[d2d::d2s::kLife] -= loss << 8;
            static_cast<void>(fighter.fight(world, walker, commands, 10.f));
            for (const auto& command : commands) {
                if (const auto* use = std::get_if<cmd::UseSkill>(&command); use && use->skill == hammer->second) cast = true;
                if (const auto* move = std::get_if<cmd::Move>(&command)) { went_x = move->x; went_y = move->y; return; }
            }
            commands.clear();
        }
    };
    bool cast = false;
    float went_x = 0, went_y = 0;
    press(0, cast, went_x, went_y);
    std::printf("life steady: cast %d, moved to %.1f %.1f\n", int(cast), double(went_x), double(went_y));
    assert(cast && went_x == 0);
    press(20, cast, went_x, went_y);
    std::printf("losing 20 a tick: moved to %.1f %.1f\n", double(went_x), double(went_y));
    assert(went_x > 0);
    for (const auto& foe : world.fight.monsters) assert(std::hypot(foe.unit.x - went_x, foe.unit.y - went_y) >= 3.f);

    // A monster's fire wall under him: out of it, to where none burns. One that's his own side's, or beside him, he leaves.
    const auto wall = data->missiles.find("vampirefirewall");
    assert(wall != data->missiles.end());
    const auto burn = [&](float wall_x, bool friendly) {
        world.fight.missiles.clear();
        for (const float off : { -0.8f, -0.4f, 0.f, 0.4f, 0.8f }) {
            auto& flame = world.fight.missiles.emplace_back();
            flame.info = &wall->second;
            flame.x = wall_x;
            flame.y = 40.f + off;
            flame.friendly = friendly;
        }
    };
    burn(40.f, true);
    press(0, cast, went_x, went_y);
    assert(cast && went_x == 0);
    burn(43.f, false);
    press(0, cast, went_x, went_y);
    assert(cast && went_x == 0);
    burn(40.f, false);
    press(0, cast, went_x, went_y);
    std::printf("in a fire: moved to %.1f %.1f\n", double(went_x), double(went_y));
    assert(went_x > 0 && std::abs(went_x - 40.f) > 1.f);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_caster_burst: %s\n", error.what());
    return 1;
}
