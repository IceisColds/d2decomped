// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Alone, an Assassin with lightning traps walks past the ordinary monsters that are immune to lightning (d2d's own rule):
// not past a unique, not where all are to be killed or that one is the errand, and not with a party. With a full Fire Blast
// and a Death Sentry she fights them too, the weakest of a pack first. Another hero alone does so in Hell, past what's
// proof against every attack it has points in. Needs the game data.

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
#include <walker.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string_view>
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
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kAssassin, "Vex"));
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    const std::uint32_t now = 3000 * kTickMs;
    world.tick({}, now, now - kTickMs);
    auto& hero = world.lead();
    const auto& ids = data->skills.class_ids[std::size_t(d2d::d2s::kAssassin)];
    const auto learn = [&](std::string_view name, int points) {
        hero.character.stats.skills[std::size_t(std::ranges::find(ids, data->skills.by_name.at(std::string(name))) - ids.begin())] = std::uint8_t(points); };
    hero.player.x = hero.target_x = 40.f;
    hero.player.y = hero.target_y = 40.f;
    hero.player.walking = false;
    learn("Fire Trauma", 1);
    learn("Lightning Sentry", 20);

    const int type = data->monsters.by_id.at("zombie1");
    auto& lightning = data->monsters.types[std::size_t(type)].diff[2].res[3];
    const auto fights = [&](int wanted, bool sweep, d2d::rules::Boss boss) {
        world.fight.monsters.clear();
        auto& foe = world.fight.monsters.emplace_back(make_monster(*data, type, 44.f, 40.f, rng, 2));
        foe.id = 1000;
        foe.boss = boss;
        d2d::autopilot::Walker walker;
        d2d::autopilot::Fighter fighter;
        std::vector<Command> commands;
        fighter.tick();
        return fighter.fight(world, walker, commands, 10.f, wanted, sweep);
    };
    using d2d::rules::Boss;
    lightning = 95;
    assert(fights(-1, false, Boss::none));
    lightning = 100;
    assert(!fights(-1, false, Boss::none));
    assert(fights(0, false, Boss::none));
    assert(fights(-1, true, Boss::none));
    assert(fights(-1, false, Boss::unique));
    open.id = d2d::rules::EveQuest::kThrone;
    assert(fights(-1, false, Boss::none));
    open.id = d2d::rules::level_ids::kBloodMoor;
    // On fire traps she has one point in it at the most, for the traps after it.
    learn("Lightning Sentry", 1);
    assert(fights(-1, false, Boss::none));
    learn("Lightning Sentry", 20);
    assert(!fights(-1, false, Boss::none));
    learn("Fire Trauma", 19);
    learn("Death Sentry", 20);
    assert(!fights(-1, false, Boss::none));
    learn("Fire Trauma", 20);
    assert(fights(-1, false, Boss::none));
    // Three of them, the furthest nearly dead: whether that's the one she goes for.
    const auto goes_for_weak = [&](int resist) {
        lightning = resist;
        world.fight.monsters.clear();
        for (int i = 0; i < 3; ++i) {
            auto& foe = world.fight.monsters.emplace_back(make_monster(*data, type, 43.f + float(i), 40.f, rng, 2));
            foe.id = 1000 + i;
            if (i == 2) foe.hit_points /= 20;
        }
        d2d::autopilot::Walker walker;
        d2d::autopilot::Fighter fighter;
        std::vector<Command> commands;
        fighter.tick();
        const bool fought = fighter.fight(world, walker, commands, 10.f);
        assert(fought);
        return fighter.engaged_near(world, 45.f, 40.f, 0.5f);
    };
    assert(goes_for_weak(100));
    assert(!goes_for_weak(50));
    learn("Death Sentry", 0);
    learn("Fire Trauma", 1);
    lightning = 100;
    assert(!fights(-1, false, Boss::none));
    world.join(make(d2d::d2s::kPaladin, "Galen")).offline_follower = true;
    world.act_as(world.lead());
    assert(fights(-1, false, Boss::none));

    World hell(&*data, -1, -1);
    hell.enter(make(d2d::d2s::kAmazon, "Kira"));
    hell.level = &open;
    hell.fight.enter(&open);
    hell.tick({}, now, now - kTickMs);
    auto& amazon = hell.lead();
    amazon.player.x = amazon.target_x = 40.f;
    amazon.player.y = amazon.target_y = 40.f;
    amazon.player.walking = false;
    const auto& hers = data->skills.class_ids[std::size_t(d2d::d2s::kAmazon)];
    amazon.character.stats.skills[std::size_t(std::ranges::find(hers, data->skills.by_name.at("Power Strike")) - hers.begin())] = 20;
    const auto fights_in = [&](int difficulty, Boss boss) {
        hell.fight.game_difficulty = difficulty;
        hell.fight.monsters.clear();
        auto& foe = hell.fight.monsters.emplace_back(make_monster(*data, type, 44.f, 40.f, rng, 2));
        foe.id = 1000;
        foe.boss = boss;
        d2d::autopilot::Walker walker;
        d2d::autopilot::Fighter fighter;
        std::vector<Command> commands;
        fighter.tick();
        return fighter.fight(hell, walker, commands, 10.f);
    };
    assert(!fights_in(2, Boss::none));
    assert(fights_in(1, Boss::none));
    assert(fights_in(2, Boss::unique));
    lightning = 50;
    assert(fights_in(2, Boss::none));
    std::puts("ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
