// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// A new game rolls its monsters on a seed of its own (game +0xd0) while the map comes from the save's
// (+0x7c, FUN_0056a090), so the pack at a gate isn't the same one game after game; without one (-seed) both are
// the map's (FUN_0052c280). Needs the game's MPQs (D2_MPQ_DIR) and the 1.14d patch (D2_PATCH_INSTALLER).

#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <spawning.hpp>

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

// Each level's monster types, in order (MonStats rows).
std::vector<int> kinds(const Spawning& spawning) {
    std::vector<int> out;
    for (const auto& region : spawning.regions)
        for (const auto& kind : region.types) out.push_back(kind.first);
    return out;
}

}  // namespace

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, 0x1234);
    assert(data);
    const auto fixed = start_spawning(*data, 1);
    data->game_seed = data->map_seed;
    const auto same = start_spawning(*data, 1);
    assert(kinds(same) == kinds(fixed) && same.game.low == fixed.game.low && same.quests.low == fixed.quests.low);
    data->game_seed = 0x9876;
    const auto other = start_spawning(*data, 1);
    assert(kinds(other) != kinds(fixed) && other.game.low != fixed.game.low);
    assert(other.objects.low == fixed.objects.low && other.objects.low == object_seed(data->map_seed).low);
    std::puts("OK: a new game's monsters are its own, its map the save's");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_new_game_monsters: %s\n", error.what());
    return 1;
}
