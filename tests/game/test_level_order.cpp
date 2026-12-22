// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// in_level_order: a table keyed by level is walked by level id, wherever the
// levels lie in memory (sweep_idle_rooms lays rooms again in that order, so a
// seed's game goes the same way each run).

#include <level.hpp>
#include <level_order.hpp>

#include <cassert>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <unordered_map>
#include <vector>

using namespace d2d::game;

int main() try {
    const auto ids_of = [](const std::vector<int>& ids) {
        std::vector<Level> levels(ids.size());               // the addresses go up as `ids` are given
        std::unordered_map<const Level*, int> table{ { nullptr, -1 } };
        for (std::size_t at = 0; at < ids.size(); ++at) {
            levels[at].id = ids[at];
            table[&levels[at]] = ids[at];
        }
        std::vector<int> walked;
        for (const auto* entry : in_level_order(table)) walked.push_back(entry->second);
        return walked;
    };
    const std::vector<int> expected{ -1, 109, 110, 111, 112 };
    assert(ids_of({ 109, 110, 111, 112 }) == expected);
    assert(ids_of({ 112, 111, 110, 109 }) == expected);
    assert(ids_of({ 111, 109, 112, 110 }) == expected);
    std::puts("OK: levels in id order, wherever they lie");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_level_order: %s\n", error.what());
    return 1;
}
