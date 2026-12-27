// SPDX-License-Identifier: GPL-3.0-or-later
#include "tick_timer.hpp"
#include <thread>
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    using namespace d2d::timing;
    using namespace std::chrono_literals;
    Log log(argv[1]);
    for (int i = 0; i < 30; ++i) {
        Tick tick(log, i, 111, 35, std::size_t(i), std::size_t(i/2));
        tick.leaving = i == 14;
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
