// SPDX-License-Identifier: GPL-3.0-or-later
// test-links:
// test-includes: apps/d2d
#include "autopilot/living_towns.hpp"

#include <cassert>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <iterator>
#include <string_view>
#include <vector>

namespace {
using namespace d2d::client::living;

struct Ground {
    Point wall{ -1, -1 };
    bool inside(float x, float y) const { return x >= 0 && y >= 0 && x < 20 && y < 20; }
    bool unit_blocked(float x, float y) const { return distance({ x, y }, wall) < 0.15f; }
};

constexpr Point kLeader{ 10, 10 };

void places() {
    for (std::size_t act = 0; act < std::size(kSpots); ++act) {
        const auto& spots = kSpots[act];
        for (std::size_t i = 0; i < spots.size(); ++i) {
            Town town;
            town.leader = kLeader;
            const Point target{ kLeader.x + spots[i].x, kLeader.y + spots[i].y };
            const auto start = along(kLeader, target, 0.5f);
            town.place(Ground{}, {}, {}, act, 7, start, i);
            assert(town.walks.size() == 1 && town.walks.front().to == target);
            assert(!reachable(Ground{ along(start, target, 0.5f) }, start, target));
            town.cancel();
            town.place(Ground{ target }, {}, {}, act, 7, start, i);
            assert(town.walks.empty() || town.walks.front().to != target);
        }
    }
    Streets lanes;
    lanes.stops = { { 12, 4 }, { 12, 17 } };
    assert(!lanes.free({ 12, 10 }));
    assert(!lanes.free({ 13, 4 }));
    assert(!reachable(Ground{}, { 1, 1 }, { 0, 1 }));
    Town town;
    town.leader = kLeader;
    town.place(Ground{}, lanes, {}, 0, 1, { 11, 10 }, 0);
    assert(!town.walks.empty() && town.walks.front().to.x < 12);
    town.place(Ground{}, lanes, {}, 0, 2, { 9, 10 }, 0);
    assert(town.walks.size() == 2 && distance(town.walks[0].to, town.walks[1].to) >= 0.8f);
    town.cancel();
    lanes.occupied.push_back({ 11, 10 });
    town.place(Ground{}, lanes, {}, 0, 1, { 11, 10 }, 0);
    assert(town.walks.empty());
    // A party that has just stopped: half a cell apart, close to the leader. Each finds a spot.
    const std::vector<Point> huddle{ { 9.2f, 10.2f }, { 9.6f, 10.8f }, { 10.0f, 10.75f }, { 9.5f, 10.5f } };
    town.cancel();
    for (std::size_t i = 0; i < huddle.size(); ++i) {
        auto others = huddle;
        others.erase(others.begin() + std::ptrdiff_t(i));
        town.place(Ground{}, {}, others, 3, int(i), huddle[i], i);
        assert(town.walks.size() == i + 1);
        for (std::size_t j = 0; j < i; ++j) assert(distance(town.walks[i].to, town.walks[j].to) >= 0.8f);
    }
}

void chores() {
    struct Hero {
        struct { bool walking = false; } player;
        bool walk_pending = false, ghost = false, out = false, body = false, away_until = false, held = false;
        int pmode = -1, take_portal = -1, take_warp = -1, interact_npc = -1, pick_item = -1;
        struct { int npc = -1; } store;
    };
    Hero hero;
    hero.walk_pending = true;   // left over from the last walk: standing still all the same
    assert(!busy(hero));
    for (auto field : { &Hero::take_portal, &Hero::take_warp, &Hero::interact_npc, &Hero::pick_item, &Hero::pmode }) {
        hero.*field = 0;
        assert(busy(hero));
        hero.*field = -1;
    }
    hero.store.npc = 0;
    assert(busy(hero));
    hero.store.npc = -1;
    hero.player.walking = true;
    assert(busy(hero));
    hero.player.walking = false;
    hero.away_until = true;
    assert(busy(hero));
}

void timing() {
    Town town;
    for (int i = 0; i < kFirstTalk; ++i) town.advance(1, kLeader, false);
    assert(town.quiet == 0 && town.walks.empty());
    town.enabled = true;
    for (int i = 1; i <= kSettle; ++i) {
        const bool ready = town.advance(1, kLeader, false);
        assert(ready == (i == kSettle));
    }
    town.place(Ground{}, {}, {}, 0, 1, { 11, 10 }, 0);
    town.place(Ground{}, {}, {}, 0, 2, { 10, 11 }, 2);
    town.advance(1, kLeader, false);
    const auto moving = town.pose(1, { 11, 10 });
    assert(moving && moving->walking && moving->pos.x > 11 && moving->pos.x < 12);
    town.enabled = false;
    assert(!town.pose(1, { 11, 10 }));
    town.enabled = true;
    while (town.quiet < kFirstTalk) {
        town.converse(true);
        assert(town.line < 0);
        town.advance(1, kLeader, false);
    }
    town.converse(true);
    assert(town.words(2) == kTalk[0][0] && town.words(1).empty());
    for (int i = 0; i < kLine; ++i) town.converse(true);
    assert(town.words(1) == kTalk[0][1]);
    town.converse(false);
    assert(town.words(1).empty());
    for (int i = 1; i < kGap; ++i) {
        town.advance(1, kLeader, false);
        town.converse(true);
        assert(town.line < 0);
    }
    town.advance(1, kLeader, false);
    town.converse(true);
    assert(town.words(1) == kTalk[1][0]);
    for (auto departure : { 0, 1, 2 }) {
        auto leaving = town;
        const bool ready = leaving.advance(departure == 2 ? 40 : 1, departure == 1 ? Point{ 11, 10 } : kLeader, departure == 0);
        assert(!ready);
        assert(leaving.walks.empty() && leaving.words(1).empty());
    }
}
}  // namespace

int main() try {
    places();
    chores();
    timing();
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
