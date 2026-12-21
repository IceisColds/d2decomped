// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// Prison of Ice done (Anya home, +0x84 2): InitFn 66 (FUN_0058eac0) makes
// Anya within 1 of marker 459 as that marker's room comes up. A player who
// joins in Harrogath runs World::act5_hide before the marker is in
// town->npcs, so she is placed on a later quest tick once the marker is
// there. Leaving and returning finds the marker already up. No game data.
#include <ai.hpp>
#include <ds1.hpp>
#include <gamedata.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <npc.hpp>
#include <quests_act5.hpp>
#include <world.hpp>
#include <world/internal.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <exception>
#include <memory>
#include <utility>

using namespace d2d::game;
using d2d::rules::PrisonQuest;

namespace {

void plain(Level& level, int id) {
    level.id = id;
    level.ds1 = d2d::ds1::Map(8, 8, 1, 1);
    level.walk.assign(std::size_t(8 * 5) * std::size_t(8 * 5), 0);
}

int anyas(const Level& town) {
    return int(std::ranges::count_if(town.npcs, [](const Npc& npc) { return npc.hc_idx == PrisonQuest::kAnya; }));
}

}  // namespace

int main() try {
    GameData data;
    data.mon_bin.assign(std::size_t(PrisonQuest::kAnya) + 1, 0);
    data.mon_npc.resize(1);
    data.mon_npc[0].code = "AN";
    data.mon_npc[0].hc_idx = PrisonQuest::kAnya;
    data.mon_npc[0].root = "monsters";
    auto town = std::make_unique<Level>();
    plain(*town, d2d::rules::level_ids::kHarrogath);
    Level* const harrogath = town.get();
    data.levels[d2d::rules::level_ids::kHarrogath] = std::move(town);

    World world(&data, -1, -1);
    world.level = harrogath;
    world.npc_states = npc_start(*harrogath);
    world.prison.anya = 2;
    world.act5_hide();                                          // join: marker 459's room not up yet
    assert(anyas(*harrogath) == 0);

    auto& marker = harrogath->npcs.emplace_back();
    marker.root = "objects";
    marker.object_id = PrisonQuest::kAnyaMarker;
    marker.x = 3;
    marker.y = 3;
    world.act5_update(0);                                       // marker now in town->npcs
    assert(anyas(*harrogath) == 1);
    grow_states(world.npc_states, *harrogath);
    assert(world.npc_states.size() == harrogath->npcs.size());
    world.act5_update(kTickMs);
    grow_states(world.npc_states, *harrogath);
    assert(anyas(*harrogath) == 1 && world.npc_states.size() == harrogath->npcs.size());

    // Returning to Harrogath: the marker is already in town->npcs, hide places her once.
    harrogath->npcs.clear();
    auto& again = harrogath->npcs.emplace_back();
    again.root = "objects";
    again.object_id = PrisonQuest::kAnyaMarker;
    again.x = 3;
    again.y = 3;
    world.npc_states = npc_start(*harrogath);
    world.act5_hide();
    assert(anyas(*harrogath) == 1);
    grow_states(world.npc_states, *harrogath);
    assert(world.npc_states.size() == harrogath->npcs.size());
    world.act5_hide();
    world.act5_update(2 * kTickMs);
    grow_states(world.npc_states, *harrogath);
    assert(anyas(*harrogath) == 1 && world.npc_states.size() == harrogath->npcs.size());

    std::puts("OK: Anya is placed in Harrogath once marker 459 is up, including a join before that room");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_anya_town: %s\n", error.what());
    return 1;
}
