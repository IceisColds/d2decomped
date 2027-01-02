// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A Paladin's Vigor for the way (d2d's own: game.exe has no autopilot): back in town with the fight's aura on he
// changes to it, and one who follows has it on for the party too, till a monster is near.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <rules.hpp>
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
    namespace ids = d2d::rules::level_ids;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    const int vigor = data->skills.by_name.at("Vigor"), concentration = data->skills.by_name.at("Concentration");
    const auto make = [&](int character_class, const char* name) {
        auto fresh = new_character(*data, character_class, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = character_class;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        character.stats.values[d2d::d2s::kLevel] = 30;
        if (character_class == d2d::d2s::kPaladin) {
            const auto& own = data->skills.class_ids[d2d::d2s::kPaladin];
            for (const int skill : { vigor, concentration, data->skills.by_name.at("Blessed Hammer") })
                character.stats.skills[std::size_t(std::ranges::find(own, skill) - own.begin())] = 5;
        }
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    std::uint32_t now = 1000;
    d2d::autopilot::Brain helper;
    helper.set_enabled(true);
    // The Paladin's aura after `ticks` of the party's play.
    const auto plays = [&](World& world, d2d::autopilot::Brain& brain, World::Player& paladin, int ticks) {
        for (int tick = 0; tick < ticks; ++tick, now += kTickMs) {
            std::vector<Order> orders;
            for (auto& command : brain.tick_party(world).commands) orders.push_back({ world.lead().id, std::move(command) });
            if (&paladin != &world.lead()) helper.assist(world, paladin, orders);
            world.tick(orders, now + kTickMs, now);
        }
        std::printf("level %d: aura %d\n", world.level->id, paladin.aura);
        std::fflush(stdout);
        return paladin.aura;
    };
    {
        World world(&*data, -1, -1);
        world.enter(make(d2d::d2s::kPaladin, "Galen"));
        world.lead().aura = concentration;
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        const int worn = plays(world, brain, world.lead(), 10);
        assert(world.level->id == ids::kRogueEncampment && worn == vigor);
        std::puts("OK: Vigor in town");
    }
    {
        World world(&*data, -1, -1);
        world.enter(make(d2d::d2s::kSorceress, "Lyra"));
        auto& galen = world.join(make(d2d::d2s::kPaladin, "Galen"));
        galen.offline_follower = true;
        const Level* moor = data->level(ids::kBloodMoor);
        assert(moor);
        const auto [spot_x, spot_y] = moor->nearest_free(float(moor->ds1.width()) / 2, float(moor->ds1.height()) / 2);
        world.arrive(moor, spot_x, spot_y, "the test");
        world.fight.monsters.clear();
        galen.aura = concentration;
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        const int on_the_way = plays(world, brain, galen, 10);
        assert(on_the_way == vigor);
        world.fight.monsters.clear();
        auto zombie = make_monster(*data, data->monsters.row("zombie1"), float(galen.player.x) + 2.f, float(galen.player.y), rng, 0);
        zombie.hit_points = zombie.stats.hit_points = 1000000;
        world.fight.add_monster(std::move(zombie), world.level);
        const int in_a_fight = plays(world, brain, galen, 70);
        assert(in_a_fight == concentration);
        std::puts("OK: a follower's Vigor on the way, Concentration in a fight");
    }
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
