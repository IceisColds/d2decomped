// SPDX-License-Identifier: GPL-3.0-or-later
// test-links:
// test-includes: apps/d2d
// test-sources: apps/d2d/autopilot/journey.cpp
#include "autopilot/journey.hpp"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>

using namespace d2d::client;

int main() try {
    const auto folder = std::filesystem::temp_directory_path() /
                        ("d2d-battles-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!std::filesystem::create_directory(folder)) return 1;
    const auto file = folder / "journey.log";
    const CareerHero hero{ "Nox", 2, true, false };
    Journey log;
    log.open(file, hero, 2, 80);
    BattleSample fight{ 4, 21, 25600, 25600, 25600 };
    log.tick(fight, 40);
    assert(!log.display());    // being in the chamber alone doesn't start the clock
    fight.after = 12800;
    fight.incoming = 512;
    fight.potions = 1;
    log.tick(fight, 1000);
    assert(log.display() && log.recent_pace() == 50);
    fight.before = 12800;
    fight.potions = 0;
    fight.incoming = 0;
    log.tick(fight, 3000);
    assert(log.recent_pace() == 0);
    fight.credited = true;
    log.tick(fight, 1000);
    log.tick(fight, 40);       // repeated credit
    const auto& best = log.records()[2][4];
    assert(best.wins == 1 && best.fastest == 5000 && best.best_pace == 20);
    assert(best.least_potions == 1 && best.least_incoming == 512 && log.display()->record);
    log.tick({}, 8000);
    assert(!log.display());
    ++fight.id;
    log.tick(fight, 40);       // partial kill can't win the speed record
    assert(best.wins == 2 && best.fastest == 5000 && !log.display()->record);
    fight = { 4, 23, 25600, 100, 25600 };
    log.tick(fight, 40);
    log.tick({}, 40);
    assert(best.retreats == 1);
    log.tick(fight, 40);
    fight.missing = true;
    log.tick(fight, 40);
    assert(best.interrupted == 1 && best.wins == 2);
    fight.missing = false;
    fight.dead = true;
    log.tick(fight, 40);
    assert(best.deaths == 1);
    fight.dead = false;
    log.tick(fight, 40);
    log.open(file, hero, 1, 80);
    assert(best.interrupted == 2);
    fight.credited = true;
    log.tick(fight, 40);
    assert(log.records()[1][4].fastest == 40 && best.fastest == 5000);
    Journey reload;
    reload.open(file, hero, 2, 80);
    assert(!reload.warning() && reload.records()[2][4].wins == 2 && reload.records()[1][4].wins == 1);
    assert(reload.records()[2][4].least_incoming == 512);
    reload.open(file, { "Nox", 2, true, true }, 2, 80);
    assert(reload.records()[2][4].wins == 0);
    {
        std::ofstream bad(file, std::ios::app);
        bad << "J1 partial";
        bad.close();
        assert(bad);
    }
    reload.open(file, hero, 2, 80);
    assert(reload.warning() && reload.records()[2][4].wins == 2);
    reload.tick(fight, 40);
    Journey recovered;
    recovered.open(file, hero, 2, 80);
    assert(recovered.warning() && recovered.records()[2][4].wins == 3);
    Journey memory;
    memory.open({}, hero, 1, 80);
    assert(memory.temporary());
    for (int index = 0; index < 5; ++index) {
        fight.boss = index;
        ++fight.id;
        memory.tick(fight, 40);
        assert(memory.records()[1][std::size_t(index)].wins == 1);
    }
    if (!std::filesystem::remove(file) || !std::filesystem::remove(folder)) return 1;
    std::puts("test_boss_journey: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
