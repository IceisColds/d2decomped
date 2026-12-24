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
    assert(farm_level("andariel") == ids::kCatacombsLevel4);
    assert(readiness_level(0, 0) == 12);
    assert(readiness_level(1, 2) == 48);
    assert(readiness_level(1, 3) == 50 && readiness_level(1, 4) == 56);     // Nightmare's Diablo and Baal
    assert(readiness_level(2, 4) == 85);
    std::printf("autopilot planner: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_planner: %s\n", error.what());
    return 1;
}
