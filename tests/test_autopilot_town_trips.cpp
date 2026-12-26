// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// When a hero goes back to town (d2d's own): a need no trip mends waits twice as long after each, and only that one.
// With one such about, a Sorceress whose potions ran out threw Fire Bolts on no mana for sixteen minutes at a time.

#include <autopilot.hpp>

#include <cassert>
#include <cstdio>
#include <exception>

int main() try {
    using d2d::autopilot::TownTrips;
    TownTrips trips;
    constexpr unsigned kDead = TownTrips::kGuard;
    assert(!trips.due(0, 0) && trips.due(kDead, 0));
    int now = 0;
    for (int trip = 0; trip < 6; ++trip) trips.made(kDead, now += 100000);
    assert(!trips.due(kDead, now + 1500) && !trips.due(kDead, now + 20000) && trips.due(kDead, now + 24000));
    assert(!trips.due(kDead | TownTrips::kMana, now + 1000) && trips.due(kDead | TownTrips::kMana, now + 1500));
    trips.made(kDead, now += 1500);                               // the potions bought, the guard as dead as before
    assert(trips.due(kDead | TownTrips::kHealing, now + 1500) && !trips.due(kDead, now + 20000));
    trips.made(0, now += 1500);
    assert(trips.due(kDead, now + 1500));
    std::puts("OK: a need no trip mends holds up no other");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_town_trips: %s\n", error.what());
    return 1;
}
