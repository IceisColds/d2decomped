// SPDX-License-Identifier: GPL-3.0-or-later
// test-links:
// test-includes: apps/d2d components/game
// test-sources: apps/d2d/autopilot/party_meter.cpp
#include "autopilot/party_meter.hpp"

#include <cassert>
#include <cstdio>
#include <exception>

int main() try {
    using d2d::client::autopilot_ui::PartyMeter;
    using d2d::game::HitSource;
    using d2d::game::ongoing_loss;
    using d2d::game::ongoing_owner;
    static_assert(ongoing_owner(true, 1, false, 2) == 1);
    static_assert(ongoing_owner(false, 1, true, 2) == 2);
    static_assert(ongoing_owner(true, 1, true, 2) == -1);
    static_assert(ongoing_owner(true, 2, true, 2) == 2);
    static_assert(ongoing_owner(false, 1, false, 1) == -1);
    static_assert(ongoing_loss(384, 3) == 384);
    static_assert(ongoing_loss(0, 1) == 0);
    static_assert(ongoing_loss(300, -1) == 0);
    static_assert(ongoing_loss(300, 1) == 256);

    PartyMeter meter;
    assert(meter.read("Lyra").total() == 0);
    meter.step();
    meter.hit("Lyra", HitSource::player, 25600);
    meter.hit("Lyra", HitSource::hireling, 12800);
    meter.hit("Nox", HitSource::pet, 6400);
    meter.hit("Nox", HitSource::ongoing, 6400);
    meter.hit("Nox", HitSource::unknown, 256);
    meter.unknown(512);
    meter.hit("Lyra", HitSource::player, -100);
    meter.totals("Lyra").raising += 0.5;
    ++meter.totals("Nox").kills;
    assert(meter.read("Lyra").total() == 38400 && meter.read("Lyra").dps == 3750);
    assert(meter.read("Nox").pets == 6400 && meter.read("Nox").ongoing == 6400);
    assert(meter.read("Nox").total() == 12800 && meter.unassigned() == 768);
    for (int i = 1; i < 125; ++i) meter.step();
    assert(meter.read("Lyra").dps == 30 && meter.read("Nox").dps == 10);
    meter.step();
    assert(meter.read("Lyra").dps == 0 && meter.read("Nox").dps == 0);
    meter.hit("Nox", HitSource::player, 1280);
    assert(meter.read("Nox").dps == 1 && meter.read("Nox").kills == 1);
    assert(meter.read("Lyra").raising == 0.5);
    meter = {};
    assert(meter.unassigned() == 0 && meter.read("Nox").total() == 0);
    std::puts("test_party_meter: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
