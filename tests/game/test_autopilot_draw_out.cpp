// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Alex's: a hero alone with three of the High Council on him and his life at 60% goes back the way he came and fights the
// first who follow (d2d's own: game.exe has no autopilot). Not while he's well, from two of them, from others, nor in a party.
// The same from a seal's boss and its pack in the Chaos Sanctuary, a Barbarian only.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <fighter.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <walker.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <variant>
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
    set_map_seed(*data, seed, 1);
    d2d::rules::Rng rng(seed);
    const auto make = [&](int cls, const char* name) {
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        character.stats.values[d2d::d2s::kMaxLife] = character.stats.values[d2d::d2s::kLife] = 1000 << 8;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kBarbarian, "Rurik"));
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    open.id = d2d::rules::level_ids::kTravincal;
    world.level = &open;
    world.fight.enter(&open);
    const std::uint32_t now = 3000 * kTickMs;
    world.tick({}, now, now - kTickMs);

    const int member = int(data->mon_bin.at(345)), zealot = data->monsters.by_id.at("zombie1");
    // Up from (20, 40) to (40, 40), so many about him there: how far his step takes him from them, along the way he came.
    const auto steps_back = [&](int type, int count, int percent, d2d::rules::Boss boss = d2d::rules::Boss::none) {
        auto& hero = world.lead();
        world.act_as(hero);
        world.fight.monsters.clear();
        hero.player.walking = false;
        hero.pmode = -1;
        auto& life = hero.character.stats.values[d2d::d2s::kLife];
        life = hero.character.stats.values[d2d::d2s::kMaxLife] / 100 * percent;
        d2d::autopilot::Walker walker;
        d2d::autopilot::Fighter fighter;
        std::vector<Command> commands;
        for (float along = 20.f; along <= 40.f; along += 1.5f) {
            hero.player.x = hero.target_x = along;
            hero.player.y = hero.target_y = 40.f;
            fighter.tick();
            static_cast<void>(fighter.fight(world, walker, commands, 10.f, -1, false));
        }
        for (int index = 0; index < count; ++index) {
            auto& foe = world.fight.monsters.emplace_back(make_monster(*data, type, 41.5f, 38.f + 2.f * float(index), rng, 1));
            foe.id = 1000 + index;
            foe.boss = boss;
        }
        commands.clear();
        fighter.tick();
        const bool busy = fighter.fight(world, walker, commands, 10.f, -1, false);
        assert(busy);
        float back = 0.f;
        for (const auto& command : commands)
            if (const auto* step = std::get_if<cmd::Move>(&command)) back = std::max(back, float(hero.player.x) - float(step->x));
        std::printf("%d of type %d, life %d%%: %.1f cells back\n", count, type, percent, double(back));
        std::fflush(stdout);
        return back;
    };
    assert(steps_back(member, 3, 60) > 1.f);
    assert(steps_back(member, 3, 100) <= 0.f);
    assert(steps_back(member, 2, 60) <= 0.f);
    assert(steps_back(zealot, 3, 60) <= 0.f);
    assert(steps_back(zealot, 3, 60, d2d::rules::Boss::minion) <= 0.f);
    open.id = d2d::rules::level_ids::kChaosSanctuary;
    assert(steps_back(zealot, 3, 60, d2d::rules::Boss::minion) > 1.f);
    assert(steps_back(zealot, 3, 60) <= 0.f);
    world.lead().character.character_class = d2d::d2s::kAmazon;
    assert(steps_back(zealot, 3, 60, d2d::rules::Boss::minion) <= 0.f);
    world.lead().character.character_class = d2d::d2s::kBarbarian;
    open.id = d2d::rules::level_ids::kTravincal;
    world.join(make(d2d::d2s::kPaladin, "Galen")).offline_follower = true;
    assert(steps_back(member, 3, 60) <= 0.f);
    std::puts("ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_draw_out: %s\n", error.what());
    return 1;
}
