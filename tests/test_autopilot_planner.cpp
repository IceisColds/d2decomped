// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <autopilot.hpp>
#include <level_ids.hpp>

#include <cassert>
#include <cstdio>
#include <exception>

int main() try {
    using namespace d2d::autopilot;
    namespace ids = d2d::rules::level_ids;
    assert(grind_level(0, 0, 1, [](int) { return false; }) == ids::kBloodMoor);
    assert(grind_level(0, 0, 3, [](int) { return false; }) == ids::kCaveLevel1);
    assert(grind_level(0, 0, 3, [](int area) { return area == ids::kCaveLevel1; }) == ids::kColdPlains);
    assert(grind_level(0, 0, 3, [](int area) { return area == ids::kColdPlains || area == ids::kCaveLevel1; }) == ids::kBloodMoor);
    // On to the next place while its monsters are about the hero's level: in Act 1 they give two to three times the
    // experience of the one before.
    const auto fresh = [](int area) { return area == ids::kCaveLevel1; };
    assert(grind_level(0, 0, 4, fresh) == ids::kColdPlains);
    assert(grind_level(0, 0, 5, fresh) == ids::kUndergroundPassageLevel1);
    assert(grind_level(0, 0, 8, fresh) == ids::kTamoeHighland);
    assert(grind_level(0, 0, 10, fresh) == ids::kJailLevel2);
    assert(grind_level(0, 2, 21, fresh) == 100);                            // the Durance, with the council dead
    assert(grind_level(1, 0, 39, fresh) == ids::kOuterCloister);            // Nightmare's as they were
    assert(farm_level("andariel") == ids::kCatacombsLevel4);
    assert(readiness_level(0, 0) == 12);
    assert(readiness_level(0, 2) == 21);                                    // Mephisto, about the level the council leaves her at
    assert(readiness_level(0, 3) == 24);                                    // Diablo, as the endgame builds begin
    assert(readiness_level(1, 2) == 44);
    assert(readiness_level(1, 3) == 46 && readiness_level(1, 4) == 52);     // Nightmare's Diablo and Baal
    assert(readiness_level(2, 3) == 78 && readiness_level(2, 3, true) == 78);     // Hell's Diablo
    assert(readiness_level(2, 4) == 82 && readiness_level(2, 4, true) == 82);     // Hell's Baal, a party and a hero alone
    assert(readiness_level(0, 3, true) == 22 && readiness_level(0, 4, true) == 28);     // alone, where the story pays best
    assert(readiness_level(1, 0, true) == 36 && readiness_level(1, 4, true) == 52);
    assert(readiness_level(2, 0, true) == 70);
    assert(training_ticks(2, true) == 12000 && training_ticks(2, false) == 45000 && training_ticks(1, true) == 45000);     // eight minutes alone in Hell
    std::printf("autopilot planner: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_planner: %s\n", error.what());
    return 1;
}
