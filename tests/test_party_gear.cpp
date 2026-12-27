// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <party_gear.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <exception>
#include <string>

using namespace d2d::autopilot;

GearOffer offer(int hero, int item, float gain, int releases = -1, bool merc = false) {
    GearOffer made{ hero, item, releases, {} };
    made.tip.hero = std::to_string(hero);
    made.tip.candidate = std::to_string(item);
    made.tip.gain = gain;
    made.tip.merc = merc;
    return made;
}

int main() try {
    auto plan = allocate_gear({ offer(0, 0, 10), offer(0, 1, 9), offer(1, 0, 8) }, 2, 2, 2);
    assert(plan.size() == 2 && plan[0].tip.candidate == "1" && plan[1].tip.candidate == "0");
    const std::vector choices{ offer(0, 0, 10), offer(1, 0, 8), offer(0, 0, 55, -1, true) };
    assert(allocate_gear(choices, 1, 1, 2).front().tip.hero == "0");
    plan = allocate_gear(choices, 1, 1, 2, 1);
    assert(plan.size() == 1 && plan.front().tip.hero == "1");
    const std::vector chain{ offer(0, 0, 10, 1), offer(1, 1, 20, 2), offer(2, 2, 30, 3),
                             offer(0, 3, 40, 1), offer(0, 3, 5, -1, true) };
    plan = allocate_gear(chain, 1, 4, 3);
    assert(plan.size() == 4 && plan.back().tip.merc);
    for (int i = 0; i < 4; ++i) assert(plan[std::size_t(i)].after == i);
    // A cycle has no available starting piece.
    assert(allocate_gear({ offer(0, 1, 5, 2), offer(1, 2, 6, 1) }, 1, 3, 2).empty());
    auto future = offer(0, 0, 100);
    future.tip.required = 35;
    assert(allocate_gear({ future, offer(0, 0, 1) }, 1, 1, 1).empty());
    // Both ring slots and the merc compete for one actual spare.
    plan = allocate_gear({ offer(0, 0, 3), offer(0, 0, 6), offer(0, 0, 9, -1, true) }, 1, 1, 1);
    assert(plan.size() == 1 && plan[0].tip.gain == 6);
    // Compare against exhaustive search on every 3x3 eligibility graph.
    for (int mask = 0; mask < 512; ++mask) {
        std::array<std::array<int, 3>, 3> weights{};
        std::vector<GearOffer> offers;
        for (int i = 0; i < 9; ++i) {
            if (!(mask & (1 << i))) continue;
            const int value = 2 + (i * 7 + mask) % 17;
            weights[std::size_t(i / 3)][std::size_t(i % 3)] = value;
            offers.push_back(offer(i / 3, i % 3, float(value)));
        }
        std::array<std::size_t, 3> order{ 0, 1, 2 };
        int expected = 0;
        do {
            expected = std::max(expected, weights[0][order[0]] + weights[1][order[1]] + weights[2][order[2]]);
        } while (std::ranges::next_permutation(order).found);
        int actual = 0, used = 0;
        for (const auto& move : allocate_gear(offers, 3, 3, 3)) {
            const int bit = 1 << std::stoi(move.tip.candidate);
            assert(!(used & bit));
            used |= bit;
            actual += int(move.tip.gain);
        }
        assert(actual == expected);
    }
    std::puts("Party gear allocation passed");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_gear: %s\n", error.what());
    return 1;
}
