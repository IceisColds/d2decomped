// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <gear_advisor.hpp>

#include <cassert>
#include <cstdio>

int main() {
    using namespace d2d::autopilot;
    GearReading a, b;
    a.ticks = b.ticks = { 9, 8, 12 };
    a.speed[0] = 95;
    b.speed[0] = 100;
    assert(timing_gain(a, b, true) == 0);
    b.ticks[0] = 8;
    b.ticks[2] = 13;
    assert(timing_gain(a, b, true) > 0);
    assert(timing_gain(a, b, false) < 0);
    b.ticks = { 0, 7, 0 };
    assert(timing_gain(a, b, true) == 5);
    GearTip ring;
    ring.hero = "Lyra";
    ring.slot = "Right ring";
    ring.gain = 8;
    auto left = ring;
    left.slot = "Left ring";
    left.gain = 15;
    auto future = ring;
    future.required = 40;
    future.gain = 100;
    auto pair = left;
    pair.slot = "Both rings";
    pair.gain = 21;
    auto other = left;
    other.hero = "Nox";
    auto merc = ring;
    merc.merc = true;
    merc.slot = "Head";
    merc.gain = 88;
    const auto best = rank_gear({ ring, future, left, other, pair, merc });
    assert(best.size() == 5);
    assert(best[0].slot == "Both rings");
    assert(best[1].hero == "Lyra" && best[1].slot == "Left ring");
    assert(best[2].hero == "Nox");
    assert(best[3].merc && best[4].required == 40);
    assert(rank_gear({}).empty());
    std::puts("Gear advisor checks passed");
}
