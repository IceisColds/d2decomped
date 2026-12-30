// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// test-includes: apps/d2d
// Find a real stand and walk for each of the eight offsets in each act.
#include "autopilot/living_towns.hpp"

#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>

#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <stdexcept>

namespace {
using namespace d2d::client::living;

void check(const d2d::game::Level& map, std::size_t act) {
    const auto lanes = streets(map);
    std::array<bool, 8> seen{};
    int count = 0;
    for (int y = 1; y < int(map.ds1.height()) && count < 8; ++y)
        for (int x = 1; x < int(map.ds1.width()) && count < 8; ++x) {
            const Point here{ float(x) + 0.5f, float(y) + 0.5f };
            if (map.unit_blocked(here.x, here.y)) continue;
            for (std::size_t i = 0; i < seen.size(); ++i) {
                if (seen[i]) continue;
                const auto offset = kSpots[act][i];
                const Point target{ here.x + offset.x, here.y + offset.y };
                const auto from = along(here, target, 1.f / std::hypot(offset.x, offset.y));
                if (!reachable(map, here, from) || !reachable(map, from, target) || !lanes.free(target)) continue;
                Town town;
                town.leader = here;
                town.place(map, lanes, {}, act, 1, from, i);
                if (town.walks.empty() || town.walks.front().to != target) throw std::runtime_error("missing town walk");
                for (int j = 0; j <= kWalk; ++j) {
                    const auto pos = along(from, target, float(j) / kWalk);
                    assert(map.inside(pos.x, pos.y) && !map.unit_blocked(pos.x, pos.y));
                }
                seen[i] = true;
                ++count;
            }
        }
    std::printf("Town %d, %d of 8 positions\n", map.id, count);
    if (count != 8) throw std::runtime_error("unreachable town position");
}
}  // namespace

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !*root || !std::filesystem::exists(std::filesystem::path(root) / "d2data.mpq")) {
        std::puts("SKIP: set D2_MPQ_DIR for generated towns");
        return D2D_TEST_SKIPPED;
    }
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    auto data = d2d::game::load_game_data(root, patch ? patch : "", 0x31415926u);
    if (!data) throw std::runtime_error("game data load failed");
    const auto& towns = d2d::rules::level_ids::kActTowns;
    for (std::size_t act = 0; act < towns.size(); ++act) {
        const auto* map = data->level(towns[act]);
        if (!map) throw std::runtime_error("town missing");
        check(*map, act);
    }
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
