// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The Arreat Summit's way down is shut while its Ancients stand, as they do in every new game (FUN_0058d090): no walk
// goes by it, and a hero up there leaves by his portal. One done with the Keep walked to it, and stood there.

#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <route.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    namespace ids = d2d::rules::level_ids;
    using Kind = d2d::autopilot::Hop::Kind;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kBarbarian, "Rurik", false, true, rng);
    Character character;
    character.name = "Rurik";
    character.character_class = d2d::d2s::kBarbarian;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = true;
    character.expansion = true;
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    d2d::autopilot::LevelGraph graph;
    graph.refresh(*data);
    const auto stand_on = [&](int level) {
        const Level* place = data->level(level);
        assert(place);
        const auto [spot_x, spot_y] = place->nearest_free(float(place->ds1.width()) / 2, float(place->ds1.height()) / 2);
        world.arrive(place, spot_x, spot_y, "the test");
    };

    stand_on(ids::kArreatSummit);
    const auto down = d2d::autopilot::next_hop_to(world, graph, ids::kAncientsWay, true), shut = d2d::autopilot::next_hop_to(world, graph, ids::kAncientsWay, false);
    const auto onward = d2d::autopilot::next_hop_to(world, graph, ids::kWorldstoneKeepLevel1, true);
    std::printf("the Summit, down: kind %d to %d, with no scroll %d; on: kind %d to %d\n", int(down.kind), down.level, int(shut.kind), int(onward.kind), onward.level);
    assert(down.kind == Kind::town_portal && shut.kind == Kind::none);
    assert(onward.level == ids::kWorldstoneKeepLevel1 && onward.kind == Kind::object);
    std::puts("OK: down from the Summit by portal");

    stand_on(ids::kAncientsWay);
    const auto climb = d2d::autopilot::next_hop_to(world, graph, ids::kArreatSummit, true);
    assert(climb.kind == Kind::warp && climb.level == ids::kArreatSummit);
    std::puts("OK: up to it on foot");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_summit: %s\n", error.what());
    return 1;
}
