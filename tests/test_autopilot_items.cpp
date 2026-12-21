// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <autopilot.hpp>
#include <d2s_items.hpp>

#include <cassert>
#include <cstdio>
#include <exception>
#include <utility>

int main() try {
    using namespace d2d::autopilot;
    ItemView unique;
    unique.quality = 7;
    unique.identified = true;
    unique.code = "rin";
    unique.location = d2d::d2s::item_location::kStored;
    assert(item_fate(unique, 20) == ItemFate::stash);
    ItemView junk;
    junk.quality = 2;
    junk.identified = true;
    junk.code = "cap";
    junk.ilvl = 1;
    junk.location = d2d::d2s::item_location::kStored;
    assert(item_fate(junk, 20) == ItemFate::sell);
    ItemView unidentified;
    unidentified.quality = 6;
    unidentified.identified = false;
    unidentified.code = "amu";
    unidentified.location = d2d::d2s::item_location::kStored;
    assert(item_fate(unidentified, 20) == ItemFate::identify);
    // A military pick (mpi) must never be ordered as a mana refill.
    assert(!is_mana("mpi") && !is_potion("mpi") && !is_healing("hpot"));
    assert(is_mana("mp5") && is_healing("hp5") && !is_mana("mp0") && !is_healing("hp6"));
    assert(is_healing("hp1") && is_mana("mp3") && is_rejuv("rvl") && is_potion("vps"));
    Snapshot snap;
    ItemView belt;
    belt.code = "hp2";
    belt.location = d2d::d2s::item_location::kBelt;
    belt.slot = 1;
    snap.items.push_back(std::move(belt));
    assert(potion_count(snap, true) == 1);
    assert(belt_slot_for(snap, true, false, false) == 1);
    junk.socketed = true;
    junk.sockets = 2;
    assert(item_fate(junk, 20) == ItemFate::stash);
    assert(item_fate(snap.items.front(), 20) == ItemFate::belt);
    std::printf("autopilot items: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_items: %s\n", error.what());
    return 1;
}
