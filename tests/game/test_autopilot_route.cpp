// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Every level of the game can be crossed: from each way in (a warp, an
// edge) the autopilot's path finder gets to each way out. An argument is
// another map seed.
#include "../case_input.hpp"

#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <route.hpp>
#include <world.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::autopilot;

namespace {

// Behind a quest's portal only: the Canyon and its tombs, Nihlathak's halls, the Uber level's.
constexpr std::array kOffTheMap{ 46, 66, 67, 68, 69, 70, 71, 72, 121, 122, 123, 124, 133 };

struct Door { int next = 0; Spot spot{}; const d2d::game::LevelWarp* warp = nullptr; };     // a way in or out, over the edge without a warp

}  // namespace

int main(int argc, char** argv) try {
    const char* mpq_dir = std::getenv("D2_MPQ_DIR");
    const char* home = std::getenv("HOME");
    const fs::path data_dir = mpq_dir ? fs::path(mpq_dir) : fs::path(home ? home : "") / "Workspace/private/diablo2";
    if (!fs::exists(data_dir / "d2data.mpq")) {
        std::printf("SKIP: no d2data.mpq in %s\n", data_dir.string().c_str());
        return D2D_TEST_SKIPPED;
    }
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    auto data = d2d::game::load_game_data(data_dir, patch ? fs::path(patch) : fs::path{}, argc > 1 ? d2d::test::arg_in<std::uint32_t>(argv[1], 1, 1000000) : 0x1234U);
    assert(data);
    LevelGraph graph;
    graph.refresh(*data);
    PathFinder finder;
    int checked = 0, failed = 0;
    // Borders with no way over are dropped (the Great Marsh's, the Flayer
    // Jungle's); every level is still to be walked to from its act's town.
    for (int id = 1; id < LevelGraph::kLevels; ++id) graph.survey(*data, id);
    for (int id = 1; id < LevelGraph::kLevels; ++id) {
        const int town = d2d::rules::level_ids::kActTowns[std::size_t(d2d::rules::level_ids::act_of(id))];
        if (graph.from(id).empty() || std::ranges::contains(kOffTheMap, id) || graph.to(id)[std::size_t(town)] < LevelGraph::kFar) continue;
        ++failed;
        std::printf("%d: no way from its town\n", id);
    }
    for (int id = 1; id < LevelGraph::kLevels; ++id) {
        for (const int next : graph.from(id)) static_cast<void>(data->level(next));          // the neighbours built
        const auto* level = data->level(id);
        if (!level || graph.from(id).empty()) continue;
        std::vector<Door> doors;
        for (const auto& warp : level->warps)
            doors.push_back({ warp.destination, d2d::game::World::warp_arrival(*level, warp.unit_x, warp.unit_y).value_or(Spot{ warp.unit_x, warp.unit_y }), &warp });
        for (const auto& entry : level->nearby)
            if (graph.walks(id, entry.level->id)) doors.push_back({ entry.level->id, {}, nullptr });
        for (const auto& entrance : doors) {
            for (const auto& out : doors) {
                if (&entrance == &out) continue;
                auto spot = entrance.spot;
                if (!entrance.warp) {                                // in over the edge, meaning to go on to `out`
                    const auto& other = *data->level(entrance.next);
                    Spot from{ float(other.ds1.width()) / 2, float(other.ds1.height()) / 2 };
                    for (const auto& warp : other.warps) from = d2d::game::World::warp_arrival(other, warp.unit_x, warp.unit_y).value_or(from);
                    const auto crossing = finder.to_edge(other, from.first, from.second, id, out.next);
                    if (!crossing.reached) continue;           // closed in `other`: its own finding
                    const auto& entry = *std::ranges::find_if(level->nearby, [&](const auto& near_by) { return near_by.level == &other; });
                    spot = { crossing.points.back().first + float(entry.dx), crossing.points.back().second + float(entry.dy) };
                }
                const auto path = out.warp ? finder.to_warp(*level, spot.first, spot.second, *out.warp) : finder.to_edge(*level, spot.first, spot.second, out.next, 0);
                ++checked;
                if (path.reached) continue;
                ++failed;
                std::printf("%d %s: no way from %d (%.1f,%.1f) to %d\n", id, level->name.c_str(), entrance.next, double(spot.first), double(spot.second), out.next);
            }
        }
    }
    std::printf("autopilot route: %d ways checked, %d closed\n", checked, failed);
    return failed == 0 ? 0 : 1;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_route: %s\n", error.what());
    return 1;
}
