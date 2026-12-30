// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// test-includes: apps/d2d
// test-sources: apps/d2d/autopilot/recap.cpp
#include "autopilot/recap.hpp"

#include <cassert>
#include <cstdio>
#include <exception>

namespace {
using namespace d2d::client::autopilot_ui;

void streaks() {
    for (int last : { 5000, 5040 }) {
        Commentary voice;
        voice.toggle();
        for (int now = 0; now <= last; now += 40) {
            voice.battle.begin(2, now);
            if (now < 4000 && now % 1000 == 0) voice.battle.kill(2, "Ember");
            if (now == 4000) voice.battle.kill(3, "Nox");
            if (now == last) voice.battle.kill(2, "Ember");
            voice.report_battle(now);
            if (now < last || last > 5000) assert(voice.caption(now).empty());
            else assert(voice.caption(now) == "Ember: 5 kills in 5s");
        }
    }
}

void escapes() {
    for (int interruption : { 0, 1, 2, 3, 4 }) {
        Commentary voice;
        voice.toggle();
        for (int now = 0; now <= 10100; now += 40) {
            voice.battle.begin(interruption == 1 && now == 120 ? 3 : 2, now);
            const int end = interruption == 2 ? 10080 : 10040;
            int life = now == 0 || now >= end ? 80 : 3;
            if (interruption == 3 && now == 120) life = 0;
            if (interruption == 4 && now == 120) voice.new_game();
            voice.battle.life(1, "Nox", life, 100);
            voice.report_battle(now);
            if (!interruption && now >= end) assert(voice.caption(now) == "Nox back from 3% life");
            else assert(voice.caption(now).empty());
        }
    }
}

void priority() {
    Commentary voice;
    voice.battle.begin(2, 0);
    voice.battle.hit("Kira", 1100 * 256);
    voice.report_battle(0);
    assert(voice.caption(0).empty());
    voice.toggle();
    voice.battle.begin(2, 0);
    voice.battle.hit("Nox", 1000 * 256 - 1);
    voice.report_battle(0);
    assert(voice.caption(0).empty());
    voice.battle.hit("Kira", 1000 * 256);
    voice.battle.hit("Rurik", 1300 * 256);
    voice.report_battle(0);
    assert(voice.caption(0) == "Rurik hits for 1300");
    d2d::autopilot::DecisionTrace trace;
    trace.state = "Retreating";
    voice.observe(trace, 40);
    assert(voice.urgent());
    voice.battle.rune("Galen", "Vex Rune");
    voice.report_battle(40);
    assert(voice.caption(40) == "Fell back toward town");
    voice.new_game();
    voice.observe(trace, 0);
    for (int now = 0; now <= 45000; now += 40) {
        voice.battle.begin(2, now);
        if (!now) voice.battle.rune("Vex", "Lo Rune\nextra");
        if (now == 20000 || now == 30000) voice.battle.hit("Rurik", 1400 * 256);
        if (now == 40000) voice.battle.rune("Vex", "Ohm Rune");
        voice.report_battle(now);
        if (now < 6000) assert(voice.urgent());
        else if (now < 10000) assert(voice.caption(now) == "Vex found Lo Rune");
        else if (now >= 21000 && now < 25000) assert(voice.caption(now) == "Rurik hits for 1400");
        else assert(voice.caption(now).empty());
    }
}
}  // namespace

int main() try {
    streaks();
    escapes();
    priority();
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
