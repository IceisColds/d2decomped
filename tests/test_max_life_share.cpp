// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: rules
// The life a unit keeps as a state changes its maximum: rules::max_life_share against game.exe's
// FUN_0055b800 run by its own code (tools/emu/max_life_share.py writes the cases).
#include <combat.hpp>

#include <cassert>
#include <cstdio>
#include <exception>
#include <iterator>

#include "max_life_share_cases.inc"

int main() try {
    int differ = 0;
    for (const auto& sample : kMaxLifeShareCases) {
        const auto got = d2d::rules::max_life_share(sample.life, sample.old_max, sample.new_max);
        if (got != sample.want && ++differ <= 5) std::printf("differ: %d of %d to %d: game.exe %d, d2d %lld\n", sample.life, sample.old_max, sample.new_max, sample.want, static_cast<long long>(got));
    }
    std::printf("%zu cases, %d differ\n", std::size(kMaxLifeShareCases), differ);
    assert(differ == 0);
    return differ == 0 ? 0 : 1;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_max_life_share: %s\n", error.what());
    return 1;
}
