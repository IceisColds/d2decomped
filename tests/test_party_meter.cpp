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
    meter.begin("Lyra", 2);
    meter.step();
    meter.hit("Lyra", HitSource::player, 256);
    meter.hit("Nox", HitSource::pet, 512);
    meter.unknown(257);
    meter.totals("Nox").raising = 1.25;
    for (int i = 0; i < 125; ++i) meter.step();
    meter.hit("Lyra", HitSource::hireling, 256);
    meter.begin("Lyra", 2);
    const auto& last = meter.last();
    assert(last.ticks == 126 && last.difficulty == 2 && last.unassigned == 257);
    assert(last.results.size() == 2 && last.results.front().name == "Lyra");
    assert(last.results.back().raising == 1.25 && last.results.front().damage == 512);
    assert(last.results.front().burst == 256 && last.results.front().when == 1);
    assert(!last.results.front().burst_best && !last.results.front().damage_best);
    assert(meter.read("Lyra").total() == 0 && meter.unassigned() == 0);
    meter.step();
    meter.hit("Lyra", HitSource::player, 256);
    meter.hit("Lyra", HitSource::ongoing, 512);
    ++meter.totals("Lyra").kills;
    meter.finish();
    meter.finish();
    assert(last.ticks == 1 && last.results.size() == 1 && last.results.front().burst == 768);
    assert(last.results.front().burst_best && last.results.front().damage_best && last.results.front().kills_best);
    meter.begin("Lyra", 1);
    meter.step();
    meter.hit("Lyra", HitSource::player, 1024);
    meter.begin("Lyra", 2);
    assert(!last.results.front().damage_best && last.difficulty == 1);
    meter.step();
    meter.hit("Lyra", HitSource::player, 768);
    meter.finish();
    assert(!last.results.front().damage_best && !last.results.front().burst_best);
    meter.begin("Nox", 2);
    assert(last.results.empty() && !last.ticks);
    meter.step();
    meter.unknown(512);
    meter.finish();
    assert(last.results.empty() && last.unassigned == 512);
    std::puts("test_party_meter: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
