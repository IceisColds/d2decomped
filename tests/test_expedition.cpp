// SPDX-License-Identifier: GPL-3.0-or-later
// test-links:
// test-includes: apps/d2d components/game
// test-sources: apps/d2d/autopilot/party_meter.cpp
#include "autopilot/expedition.hpp"
#include "autopilot/party_meter.hpp"

#include <cassert>
#include <cstdio>
#include <exception>

namespace {
using namespace d2d::client::autopilot_ui;
using d2d::game::HitSource;

void attribution() {
    PartyMeter meter;
    Expeditions runs;
    meter.step();
    meter.hit("Nox", HitSource::pet, 10000);
    meter.hit("Nox", HitSource::hireling, 9000);
    meter.hit("Nox", HitSource::ongoing, 7000);
    meter.hit("Vex", HitSource::unknown, 50000);
    meter.hit("Vex", HitSource::player, 1500);
    meter.hit("Vex", HitSource::player, 1400);
    const auto nox = meter.tick_damage("Nox");
    const auto vex = meter.tick_damage("Vex");
    assert(nox.total == 26000 && nox.direct_peak == 0);
    assert(vex.total == 2900 && vex.direct_peak == 1500);
    runs.begin("countess", 2, 1000, 4);
    runs.damage("Nox", nox.total, nox.direct_peak);
    runs.damage("Vex", vex.total, vex.direct_peak);
    runs.find(0, 6, "rin");
    runs.find(1, 5, "cap");
    runs.find(2, 7, "rin");
    runs.find(3, 2, "r25");
    runs.finish(1040, 4);
    meter.step();
    assert(!meter.tick_damage("Vex").direct_peak && !meter.tick_damage("Nox").total);
    runs.begin("countess", 2, 1040, 4);
    runs.find(4, 2, "r26");
    runs.find(5, 2, "r33");
    runs.find(6, 2, "r29");
    runs.enter();   // re-entry before FarmStats::finish
    assert(!runs.sampling());
    runs.damage("Galen", 80000, 80000);
    runs.finish(1080, 5);
    const auto& run = runs.history().front();
    assert(run.number == 5 && run.duration == 80 && run.difficulty == 2);
    assert(run.mvp == "Nox" && run.damage == 26000 && !run.tied);
    assert(run.hitter == "Vex" && run.hit == 1500 && run.row == 5);
    runs.begin("countess", 2, 1080, 5);
    runs.damage("Galen", 40, 0);
    runs.damage("Vex", 40, 40);
    runs.find(7, 7, "rin");
    runs.find(8, 7, "cap");
    runs.find(9, 2, "r25");
    runs.finish(1120, 6);
    assert(runs.history().front().tied && runs.history().front().row == 7);
}

void recovery() {
    for (int trial = 0; trial < 6; ++trial) {
        Expeditions runs;
        runs.begin("countess", 1, 0, 0);
        runs.life("Kira", 3, 0, 80, 100);
        for (int now = 40; now <= 10040; now += 40) {
            if (trial == 1 && now == 120) runs.pause();
            if (trial == 2 && now == 120) continue;
            const int area = trial == 3 && now == 120 ? 4 : 3;
            const int life = trial == 4 && now == 120 ? 0 : 5;
            runs.life("Kira", area, now, life, 100);
        }
        runs.life("Kira", 3, trial == 5 ? 10080 : 10040, 50, 100);
        runs.finish(10120, 1);
        const auto& run = runs.history().front();
        if (trial == 0) assert(run.survivor == "Kira" && run.lowest == 5);
        else assert(run.survivor.empty());
    }
}

void boundaries() {
    Expeditions runs;
    runs.begin("countess", 1, 0, 0);
    runs.damage("Nox", 1000, 1000);
    runs.enter();
    runs.finish(40, 0);
    assert(runs.history().empty());
    runs.begin("countess", 1, 40, 0);
    runs.damage("Nox", 500, 500);
    runs.finish(80, 0);
    runs.begin("baal", 1, 80, 0);
    runs.finish(120, 1);
    assert(runs.history().front().mvp.empty() && runs.history().front().duration == 40);
    for (int i = 1; i <= int(Expeditions::capacity); ++i) {
        runs.begin("baal", 2, i * 200, i);
        runs.finish(i * 200 + 40, i + 1);
    }
    assert(runs.history().size() == Expeditions::capacity && runs.history().back().number == 2);
}
}  // namespace

int main() try {
    attribution();
    recovery();
    boundaries();
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
