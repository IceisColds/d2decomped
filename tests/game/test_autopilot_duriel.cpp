// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A hero alone at Duriel (d2d's own: game.exe has no autopilot). His lair has no dead to raise, so a Necromancer whose
// skeletons are gone leaves for new ones, unless Duriel's all but dead, and comes back once he has them all.

#include <ai.hpp>
#include <autopilot.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <monster_ids.hpp>
#include <protocol.hpp>
#include <quests.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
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
    using Tombs = d2d::rules::SevenTombsQuest;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kNecromancer, "Nox", false, true, rng);
    Character character;
    character.name = "Nox";
    character.character_class = d2d::d2s::kNecromancer;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    character.stats.values[d2d::d2s::kLevel] = 20;
    character.stats.values[d2d::d2s::kGold] = 20000;
    for (int potion = 0; potion < 8; ++potion) {                    // neither poor nor thirsty: no other errand first
        auto& drink = character.items.emplace_back();
        drink.id = 9000 + potion;
        drink.code = potion < 6 ? "hp3" : "tsc";
        drink.location = d2d::d2s::item_location::kStored;
        drink.panel = d2d::d2s::item_panel::kInventory;
        drink.column = 8 + potion / 4;
        drink.row = potion % 4;
    }
    for (int quest = 0; quest < Tombs::kQuest; ++quest) d2d::rules::quest::set(character.header.quests[0], quest, 0);
    d2d::rules::quest::set(character.header.quests[0], Tombs::kQuest, 2);
    d2d::rules::quest::set(character.header.quests[0], Tombs::kQuest, 5);
    const int raise = data->skills.by_name.at("Raise Skeleton");
    const auto& own = data->skills.class_ids[d2d::d2s::kNecromancer];
    character.stats.skills[std::size_t(std::ranges::find(own, raise) - own.begin())] = 10;
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = true;
    character.expansion = true;
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    world.set_waypoint(waypoint_index(*data, ids::kLutGholein));
    world.set_waypoint(waypoint_index(*data, ids::kCanyonOfTheMagi));
    auto& nox = world.lead();
    const Level* lair = data->level(Tombs::kLair);
    assert(lair && world.tombs.true_tomb > 0);
    world.portal[6] = { data->level(world.tombs.true_tomb), 20.f, 20.f, 0 };       // the way down, open since he went in

    d2d::autopilot::Brain brain;
    std::string objective;
    bool began_again = false;
    std::uint32_t now = 1000;
    const auto run = [&](int most, const auto& until) {
        for (int tick = 0; tick < most && !until(); ++tick, now += kTickMs) {
            auto& values = nox.character.stats.values;
            values[d2d::d2s::kLife] = nox.character.stats.get(d2d::d2s::kMaxLife);
            auto decision = brain.tick_party(world);
            objective = decision.status.objective;
            began_again = began_again || decision.action != d2d::autopilot::ClientAction::none;
            std::vector<Order> orders;
            for (auto& command : decision.commands) orders.push_back({ nox.id, std::move(command) });
            world.tick(orders, now + kTickMs, now);
        }
        return until();
    };
    // Into the lair, `share` percent of Duriel's life left and `army` skeletons about: whether he makes for town.
    const auto leaves = [&](int share, int army) {
        brain = {};
        brain.set_enabled(true);
        world.portal[0] = world.portal[1] = {};
        world.arrive(lair, 27.7f, 38.7f, "the test");
        world.fight.monsters.clear();
        nox.pets.clear();
        auto duriel = make_monster(*data, d2d::rules::monster_ids::kDuriel, 27.f, 41.f, rng, 0);
        duriel.hit_points = duriel.stats.hit_points * share / 100;
        world.fight.add_monster(std::move(duriel), lair);
        const auto& row = *data->skills.get(raise);
        for (int number = 0; number < army; ++number)
            world.fight.summon_one(row, data->monsters.row(row.summon), 20, world.fight.calc_env(), 23.f, 40.f + 0.3f * float(number), now);
        assert(std::ssize(nox.pets) == army);
        return run(5, [&] { return objective == "Back to town"; });
    };
    assert(!leaves(100, 5) && objective == "Duriel");
    assert(!leaves(100, 1));
    assert(!leaves(5, 0));
    assert(leaves(100, 0));
    std::puts("OK: his skeletons gone, he leaves Duriel");
    assert(run(6000, [&] { return world.level->id == ids::kCanyonOfTheMagi && objective == "New skeletons"; }) && !began_again);
    std::puts("OK: he goes for new ones where there are monsters");
    const auto& row = *data->skills.get(raise);
    const auto more = [&](int count) {
        for (int number = 0; number < count; ++number)
            world.fight.summon_one(row, data->monsters.row(row.summon), 20, world.fight.calc_env(), float(nox.player.x), float(nox.player.y), now);
        now += kTickMs;
        objective.clear();
        return run(3, [&] { return objective == "Duriel"; });
    };
    nox.pets.clear();
    assert(!more(4) && more(1));
    std::puts("OK: with all he may have he goes back");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_duriel: %s\n", error.what());
    return 1;
}
