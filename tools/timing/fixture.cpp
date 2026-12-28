// SPDX-License-Identifier: GPL-3.0-or-later
#include "tick_timer.hpp"
#include <thread>
#include <vector>

namespace {
struct TestLevel {
    struct Pick {
        int layer{}, orient{}, tile{}, hidden{}, cell{}, stamp{}, no_fade{}, frame{}, frames{}, group{}, pops{};
        int warp_room{}, warp_id{}, warp_lit{};
    };
    struct Tile { int cell{}, pick{}; };
    struct Patch { int x{}, y{}, old_tile{}, tile{}; };
    std::vector<std::vector<Pick>> picks{{Pick{}}}, drawn;
    std::vector<std::array<std::vector<Tile>, 2>> room_tiles{1};
    std::vector<Patch> patches;
    std::vector<int> walk{0}, tile_walk{0};
    const auto& shown() const { return drawn.empty() ? picks : drawn; }
};

bool check_lays() {
    using namespace d2d::timing;
    if (active->all_lays.values != LayMetrics{}.values || active->sweep_lays.values != LayMetrics{}.values) return false;
    TestLevel level;
    record_lay(LayMetric::direct);
    Scope world(world_tick);
    Scope sweep(room_sweep);
    record_lay(LayMetric::direct);
    { LayCheck check(level); level.drawn = level.picks; }
    { LayCheck check(level); level.drawn.front().front().warp_lit = 1; }
    { LayCheck check(level); level.picks.front().front().tile = 1; }
    { LayCheck check(level); level.walk.front() = 1; }
    { LayCheck check(level); level.tile_walk.front() = 1; }
    { LayCheck check(level); level.patches.emplace_back(); }
    { LayCheck check(level); level.room_tiles.front().front().emplace_back(); }
    const auto& subset = active->sweep_lays.values;
    return active->current == room_sweep && active->all_lays.values[std::size_t(LayMetric::direct)] == 2 &&
        subset[std::size_t(LayMetric::direct)] == 1 && subset[std::size_t(LayMetric::completed)] == 7 &&
        subset[std::size_t(LayMetric::identical)] == 1;
}
} // namespace
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    using namespace d2d::timing;
    using namespace std::chrono_literals;
    Log log(argv[1]);
    for (int i = 0; i < 30; ++i) {
        Tick tick(log, i, 111, 35, std::size_t(i), std::size_t(i/2));
        tick.leaving = i == 14;
        if (!check_lays()) return 3;
        {
            Scope phase(snapshot);
            std::this_thread::sleep_for(1ms);
        }
        {
            Scope phase(party);
            Scope decision(brain);
            std::this_thread::sleep_for(1ms);
        }
        {
            Scope phase(world_tick);
            std::this_thread::sleep_for(1ms);
            phase.phase(crowd_track);
            std::this_thread::sleep_for(1ms);
            phase.phase(restamp);
            std::this_thread::sleep_for(1ms);
            Scope loading(level_load);
            std::this_thread::sleep_for(1ms);
        }
        Scope target(targets);
        std::this_thread::sleep_for(1ms);
        {
            Scope nested(pathfinding);
            std::this_thread::sleep_for(2ms);
        }
        Scope pause(excluded);
        std::this_thread::sleep_for(1ms);
    }
    log.finish();
}
