// SPDX-License-Identifier: GPL-3.0-or-later
// Exercise the real hash and CSV paths without a game installation.
#include "trace.hpp"

int main(int argc, char** argv) {
    using namespace d2d;
    const std::string_view change = argc == 2 ? argv[1] : "";
    test::equality::Trace trace;
    std::vector<game::Monster> population(change == "long" ? 400 : 2);
    population[0].id = 41;
    population[0].mode = "DD";
    population[0].hit_points = 0;
    population[1].id = 42;
    population[1].hit_points = 100;
    std::vector<game::Missile> shots(1);
    shots[0].velocity_x = 1.0f;
    const int limit = change == "long" ? 22500 : 12;
    for (int tick = 0; tick < limit; ++tick) {
        if (tick == 7) {
            if (change == "corpse") population[0].corpse_used = true;
            if (change == "order") std::swap(population[0], population[1]);
            if (change == "high") ++population[1].seed.high;
            if (change == "stamp") ++population[1].unit.room_stamp;
            if (change == "float") shots[0].velocity_x = std::bit_cast<float>(0x3f800001u);
        }
        trace.write(tick, 4660, tick < 5 ? 4660 : 4661, tick == 4, [&](test::equality::Frame& frame) {
            for (const auto& entry : population) frame.monster(frame.monsters, entry);
            frame.shots(shots);
        });
    }
    trace.finish();
}
