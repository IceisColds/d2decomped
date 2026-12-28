// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A Necromancer alone shuts a boss or a unique near him in a Bone Prison, once in ten seconds, and shoots over it (d2d's
// own: game.exe has no autopilot). Not a common monster, not from far off, and not who hasn't learnt it.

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
    world.enter(make(d2d::d2s::kNecromancer, "Nox"));
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    const std::uint32_t now = 3000 * kTickMs;
    world.tick({}, now, now - kTickMs);

    const int prison = data->skills.by_name.at("Bone Prison");
    const auto& learnable = data->skills.class_ids[d2d::d2s::kNecromancer];
    const auto place = std::size_t(std::ranges::find(learnable, prison) - learnable.begin());
    const int zombie = data->monsters.by_id.at("zombie1");
    // How many prisons go round the one that far off, in so many ticks.
    const auto prisons = [&](d2d::rules::Boss boss, float off, int ticks, int points = 20) {
        auto& hero = world.lead();
        world.act_as(hero);
        world.fight.monsters.clear();
        hero.character.stats.values[d2d::d2s::kLevel] = 80;
        hero.character.stats.skills[place] = std::uint8_t(points);
        hero.player.x = hero.target_x = 40.f;
        hero.player.y = hero.target_y = 40.f;
        auto& foe = world.fight.monsters.emplace_back(make_monster(*data, zombie, 40.f + off, 40.f, rng, 1));
        foe.id = 1000;
        foe.boss = boss;
        d2d::autopilot::Walker walker;
        d2d::autopilot::Fighter fighter;
        int cast = 0;
        for (int tick = 0; tick < ticks; ++tick) {
            std::vector<Command> commands;
            hero.pmode = -1;
            hero.player.walking = false;
            hero.character.stats.values[d2d::d2s::kMana] = hero.character.stats.values[d2d::d2s::kMaxMana] = 500 << 8;
            fighter.tick();
            static_cast<void>(fighter.fight(world, walker, commands, 10.f, -1, false));
            cast += int(std::ranges::count_if(commands, [&](const Command& command) {
                const auto* use = std::get_if<cmd::UseSkill>(&command);
                return use && use->skill == prison; }));
        }
        std::printf("%.0f cells off, %d ticks, %d points: %d prisons\n", double(off), ticks, points, cast);
        std::fflush(stdout);
        return cast;
    };
    assert(prisons(d2d::rules::Boss::unique, 4.f, 100) == 1);
    assert(prisons(d2d::rules::Boss::superunique, 4.f, 300) == 2);
    assert(prisons(d2d::rules::Boss::none, 4.f, 100) == 0);
    assert(prisons(d2d::rules::Boss::unique, 9.5f, 1) == 0);
    assert(prisons(d2d::rules::Boss::unique, 4.f, 100, 0) == 0);
    std::puts("ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
