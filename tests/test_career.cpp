// SPDX-License-Identifier: GPL-3.0-or-later
// test-links:
// test-sources: apps/d2d/autopilot/career.cpp
// test-includes: apps/d2d
#include "autopilot/career.hpp"

#include <cassert>
#include <cstdio>
#include <exception>
#include <sstream>

int main() try {
    d2d::client::CareerStats stats;
    stats.hero = { "Lyra", 1, true, false };
    std::istringstream journal(
        "100\tLyra\t1\t1\t0\t0\t2\t6\tchampion\t1\tfallen\t0\r\n"
        "101\tLyra\t1\t1\t0\t0\t2\t6\tdrop\t3000\t-\t0\n"
        "102\tLyra\t1\t1\t0\t1\t2\t40\tsuperunique\t1\tboss\t1\n"
        "103\tLyra\t1\t1\t0\t1\t2\t40\tsale\t12000\t-\t0\n"
        "104\tLyra\t1\t1\t1\t1\t2\t40\tdeath\t1\t-\t0\n"
        "105\tLyra\t1\t0\t0\t1\t2\t40\tdeath\t1\t-\t0\n"
        "106\tLyra\t2\t1\t0\t1\t2\t40\tdeath\t1\t-\t0\n"
        "107\tNox\t1\t1\t0\t1\t2\t40\tdeath\t1\t-\t0\n");
    stats.read(journal);
    assert(!stats.warning && stats.deaths == 0 && stats.current.kills == 2);
    assert(stats.best.elites == 2 && stats.best.bosses == 1 && stats.best.gold == 15000);
    assert(stats.champions == 1 && stats.supers == 1 && stats.largest_sale == 12000);
    stats.record("death", 1, true, 40);
    stats.record("xp_loss", 500, false, 40);
    stats.record("gold_loss", 200, false, 40);
    stats.record("gold_loss", 100, false, 40);
    assert(stats.deaths == 1 && stats.current.kills == 0 && stats.current.gold == 0);
    assert(stats.best.kills == 2 && stats.worst_experience_loss == 500);
    assert(stats.gold_lost == 300 && stats.worst_gold_loss == 200);
    stats.record("minion", 1, false, 41);
    stats.record("unique", 1, false, 41);
    stats.record("normal", 1, false, 41);
    stats.record("drop", 3000000000ULL, false, 41);
    stats.record("drop", 3000000000ULL, false, 41);
    assert(stats.best.kills == 3 && stats.current.elites == 1 && stats.best.elites == 2);
    assert(stats.total.kills == 5 && stats.total.bosses == 1 && stats.total.elites == 3);
    assert(stats.best.gold == 6000000000ULL && stats.total.gold == 6000015000ULL);
    assert(stats.largest_drop == 3000000000ULL && stats.minions == 1 && stats.uniques == 1);
    std::istringstream broken(
        "108\tLyra\t1\t1\t0\t1\t2\t41\tsale\t-8\t-\t0\n"
        "109\tLyra\t1\t1\t0\t1\t2\t41\tunknown\t1\t-\t0\n"
        "110\tLyra\t1\t1\t0\t1\t2\t41\tdeath\t1\t-\t0");
    stats.read(broken);
    assert(stats.warning && stats.deaths == 1 && stats.sales == 12000 && stats.total.kills == 5);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
