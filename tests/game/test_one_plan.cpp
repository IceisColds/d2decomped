// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <level.hpp>
#include <route.hpp>

#include <cassert>
#include <cstdio>
#include <exception>

int main() try {
    using namespace d2d::autopilot;
    d2d::game::Level field;
    field.ds1 = d2d::ds1::Map(32, 32, 1, 1);
    field.walk.resize(160 * 160);
    PathFinder travel, attack;
    const auto route = [&](PathFinder& finder) {
        return finder.to_spot(field, 4.f, 5.f, 24.f, 25.f, 1.f).reached;
    };
    assert(route(travel) && route(attack));
    {
        PathFinder::OnePlan limit(travel, attack);
        assert(route(attack));
        assert(!route(travel) && !route(attack));
    }
    {
        PathFinder::OnePlan next(travel, attack);
        assert(route(travel) && !route(attack));
    }
    assert(route(attack) && route(travel));
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
