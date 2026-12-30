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
    // A pre-timeline J1 fight is still a record. Custom names must stay on one line.
    const auto old = folder / "old.log";
    {
        std::ofstream seed(old);
        seed << "J1 \"Nox\" 2 1 0 1700000000 2 80 \"Baal\" \"Victory\" 4 1 1 5000 25600 512 1\n";
        seed.close();
        assert(seed);
    }
    Journey path;
    path.open(old, hero, 2, 80);
    assert(path.count(Chapter::bosses) == 1 && path.records()[2][4].fastest == 5000);
    path.visit(83, "Travincal", 80);
    path.visit(83, "Travincal", 80);
    path.visit(83, "Travincal", 81);
    assert(path.count(Chapter::progress) == 2);
    assert(path.entry(Chapter::progress, 0).title == "Reached level 81");
    path.note(Chapter::finds, "Travincal", "Lyra found \"Raven\"\nFrost");
    path.note(Chapter::setbacks, "Travincal", "Emergency exit");
    path.open(old, hero, 1, 81);
    path.visit(83, "Travincal", 81);
    assert(path.count(Chapter::progress) == 3);
    for (int index = 0; index < 300; ++index) path.note(Chapter::finds, "Tower", std::to_string(index));
    Journey loaded;
    loaded.open(old, hero, 2, 81);
    loaded.visit(83, "Travincal", 81);
    assert(!loaded.warning() && loaded.count(Chapter::all) == 306);
    assert(loaded.count(Chapter::progress) == 3 && loaded.count(Chapter::setbacks) == 1);
    assert(loaded.entry(Chapter::finds, 300).title == "Lyra found \"Raven\" Frost");
    assert(loaded.entry(Chapter::all, 0).title == "299");
    assert(loaded.entry(Chapter::all, 305).battle.boss == 4);
    assert(loaded.entry(Chapter::all, 305).battle.incoming == 512);
    assert(loaded.entry(Chapter::setbacks, 0).level == 81);
    // Existing finds and J1 victories share the timeline without duplicating All.
    assert(loaded.count(Chapter::moments) == 302);
    assert(loaded.entry(Chapter::moments, 301).battle.boss == 4);
    assert(loaded.entry(Chapter::moments, 0).title == "299");
    loaded.survival(83, "Travincal", 80, 100);
    loaded.survival(83, "Travincal", 25, 100);
    for (int i = 0; i < 249; ++i) loaded.survival(83, "Travincal", 10, 100);
    loaded.survival(83, "Travincal", 50, 100);
    assert(loaded.entry(Chapter::moments, 0).title == "Close call  10% to 50% life");
    loaded.survival(83, "Travincal", 20, 100);
    loaded.survival(83, "Travincal", 80, 100);
    assert(loaded.count(Chapter::moments) == 303);
    loaded.note(Chapter::moments, "Lyra", "Led damage  1234");
    Journey reopened;
    reopened.open(old, hero, 2, 81);
    assert(!reopened.warning() && reopened.count(Chapter::moments) == 304);
    assert(reopened.count(Chapter::all) == 308 && reopened.count(Chapter::finds) == 301);
    assert(reopened.entry(Chapter::moments, 0).area == "Lyra");
    assert(reopened.entry(Chapter::moments, 1).area == "Travincal");
    const auto sample = [&](int life) { reopened.survival(83, "Travincal", life, 100); };
    sample(15); sample(80);  // Loading at low life is not a crossing.
    sample(20); sample(0); sample(80);
    sample(20); reopened.survival(0, {}, 0, 0); sample(80);
    sample(20); reopened.survival(84, "Cave", 90, 100); sample(80);
    sample(20);
    for (int i = 0; i < 250; ++i) sample(30);
    sample(80);
    sample(20);
    reopened.open(old, hero, 2, 81);
    sample(80);
    assert(reopened.count(Chapter::moments) == 304);
    reopened.open(old, { "Other", 2, true, false }, 2, 81);
    assert(!reopened.count(Chapter::moments));
    if (!std::filesystem::remove(old)) return 1;
    if (!std::filesystem::remove(file) || !std::filesystem::remove(folder)) return 1;
    std::puts("test_boss_journey: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
