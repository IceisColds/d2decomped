// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: rules
// A pet after its owner at a level's first column or row: the spots ahead of the
// owner lie past the edge, and halfway to them is still by the edge. game.exe
// halves unsigned (FUN_005e3ea0), its subtiles being the act's, never negative;
// d2d's are the level's, and one unsigned came out two billion off, past what
// the pather can measure: a Necromancer's pets crashed the game there.
#include <pets.hpp>
#include <rules.hpp>

#include <cassert>
#include <cstdio>
#include <exception>
#include <utility>

using namespace d2d::rules;

int main() try {
    const auto area_at = [](int, int, int, int) { return 1; };
    const auto near_edge = [](int spot) { return spot >= -10 && spot <= 60; };
    int moves = 0;
    bool halfway = false;
    for (const auto& [owner_x, owner_y] : { std::pair{ 0, 5 }, std::pair{ 5, 0 }, std::pair{ 0, 0 } }) {
        PetView view;
        view.x = owner_x == 0 ? 0 : 40;
        view.y = owner_x == 0 ? 40 : 0;
        view.owner_x = view.cur_x = view.end_x = owner_x;
        view.owner_y = view.cur_y = view.end_y = owner_y;
        view.velocity = view.run = 5;
        Rng seed(1);
        const auto try_move = [&](const MercMove& move) {
            assert(near_edge(move.x) && near_edge(move.y));
            halfway = halfway || move.x == -4 || move.y == -4;     // (0 - 8) / 2
            ++moves;
            return false;
        };
        static_cast<void>(necropet_think(view, seed, area_at, try_move));
    }
    assert(moves >= 48 && halfway);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_pet_follow_edge: %s\n", error.what());
    return 1;
}
