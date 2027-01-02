// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Rescue on Mount Arreat (d2d's own: game.exe has no autopilot): a hero leaves a cage's door alone while its prisoners
// aren't up, for a door broken then frees none of them and the quest is lost for that game. With them up, or beside
// the door, he breaks it. Needs the game's MPQs (D2_MPQ_DIR) and the 1.14d patch (D2_PATCH_INSTALLER).

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
#include <fighter.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <quests_act5.hpp>
#include <route.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstddef>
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
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kAssassin, "Vex", false, true, rng);
    Character character;
    character.name = "Vex";
    character.character_class = d2d::d2s::kAssassin;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    character.expansion = true;
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    const Level* highlands = data->level(d2d::rules::level_ids::kFrigidHighlands);
    assert(highlands);
    world.level = highlands;
    world.fight.enter(highlands);
    auto& vex = world.lead();
    vex.player.y = 40.f;

    const auto put = [&](int base, float x) -> Monster& {
        const auto& types = data->monsters.types;
        const auto row = std::ranges::find(types, base, &std::ranges::range_value_t<decltype(types)>::base);
        assert(row != types.end());
        auto& unit = world.fight.monsters.emplace_back(make_monster(*data, int(row - types.begin()), x, 40.f, rng, 0));
        unit.id = 1000 + int(world.fight.monsters.size());
        return unit;
    };
    // How many foes she sees with the door 6 or 3 cells off.
    const auto foes = [&](float off) {
        vex.player.x = 46.f - off;
        return d2d::autopilot::Fighter{}.hostiles(world, 10.f);
    };
    world.fight.monsters.clear();
    put(d2d::rules::RescueQuest::kDoor, 46.f);
    assert(foes(6.f) == 0);
    std::puts("OK: a cage's door is left alone before its prisoners are up");
    assert(foes(3.f) == 1);
    std::puts("OK: not from beside it");
    auto& prisoner = put(d2d::rules::RescueQuest::kPrisoner, 47.5f);
    prisoner.cage = 0;
    assert(foes(6.f) == 1);
    prisoner.unit.x = 52.f;                                     // another cage's
    assert(foes(6.f) == 0);
    std::puts("OK: with them up she breaks it from where she stands");

    // From cage to cage: each room that holds one, once.
    std::vector<bool> seen(highlands->rooms.size(), false);
    for (int cage = 0; cage < d2d::rules::RescueQuest::kCages; ++cage) {
        const int room = d2d::autopilot::room_with_object(*highlands, d2d::rules::RescueQuest::kCage, seen, 46.f, 40.f);
        assert(room >= 0 && !seen[std::size_t(room)]);
        seen[std::size_t(room)] = true;
    }
    assert(d2d::autopilot::room_with_object(*highlands, d2d::rules::RescueQuest::kCage, seen, 46.f, 40.f) == -1);
    std::puts("OK: the map's three cages, one after the other");
    auto snap = d2d::autopilot::snapshot_from(world);
    const d2d::autopilot::Errand cages{ .kind = d2d::autopilot::Errand::Kind::clear, .quest = d2d::rules::RescueQuest::kQuest };
    snap.difficulty = 2;
    assert(d2d::autopilot::straight_to_cages(snap, cages));
    snap.difficulty = 1;
    assert(!d2d::autopilot::straight_to_cages(snap, cages));
    std::puts("OK: alone she goes straight to them in Hell only");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_cage_door: %s\n", error.what());
    return 1;
}
