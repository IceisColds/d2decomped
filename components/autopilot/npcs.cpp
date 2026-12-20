// SPDX-License-Identifier: GPL-3.0-or-later
// The townsfolk by the service they do (npc_menu.hpp's menus, hire.hpp's
// kMercNpcs).
#include "autopilot.hpp"

#include <level_ids.hpp>
#include <monster_ids.hpp>

#include <algorithm>
#include <array>
#include <cstddef>

namespace d2d::autopilot {

namespace {

namespace who = d2d::rules::monster_ids;

int of_act(const std::array<int, 5>& by_act, int act) { return by_act[std::size_t(std::clamp(act, 0, 4))]; }

}  // namespace

const NpcView* find_npc(const Snapshot& snap, int hc_idx) {
    if (hc_idx < 0) return nullptr;
    const auto found = std::ranges::find(snap.npcs, hc_idx, &NpcView::hc_idx);
    return found == snap.npcs.end() ? nullptr : &*found;
}

std::optional<Spot> whereabouts(const Snapshot& snap, int hc_idx) {
    if (const auto* npc = find_npc(snap, hc_idx)) return Spot{ npc->x, npc->y };
    return snap.world && snap.world->level ? placed_monster(*snap.game_data, *snap.world->level, hc_idx) : std::nullopt;
}

const NpcView* find_operate(const Snapshot& snap, int operate_fn) {
    const auto found = std::ranges::find(snap.npcs, operate_fn, &NpcView::operate_fn);
    return found == snap.npcs.end() ? nullptr : &*found;
}

int town_of_act(int act) { return d2d::rules::level_ids::kActTowns[std::size_t(std::clamp(act, 0, 4))]; }
int healer_npc(int act) { return of_act({ who::kAkara, who::kFara, who::kOrmus, who::kJamella, who::kMalah }, act); }
int repair_npc(int act) { return of_act({ who::kCharsi, who::kFara, who::kHratli, who::kHalbu, who::kLarzuk }, act); }
// Kashya, Greiz, Asheara, Tyrael (who only brings one back) and Qual-Kehk.
int hire_npc(int act) { return of_act({ who::kKashya, 198, who::kAsheara, 367, 515 }, act); }

}  // namespace d2d::autopilot
