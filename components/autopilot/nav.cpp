// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot.hpp"

#include <level_ids.hpp>
#include <monster_ids.hpp>
#include <object_ids.hpp>
#include <quests_act5.hpp>

#include <cmath>

namespace d2d::autopilot {

float distance_cells(float from_x, float from_y, float to_x, float to_y) {
    const float delta_x = to_x - from_x, delta_y = to_y - from_y;
    return std::sqrt(delta_x * delta_x + delta_y * delta_y);
}

const NpcView* find_npc(const Snapshot& snap, int hc_idx) {
    if (hc_idx < 0) return nullptr;
    for (const auto& npc : snap.npcs)
        if (npc.hc_idx == hc_idx) return &npc;
    return nullptr;
}

const NpcView* find_operate(const Snapshot& snap, int operate_fn) {
    for (const auto& npc : snap.npcs)
        if (npc.operate_fn == operate_fn) return &npc;
    return nullptr;
}

const WarpView* find_warp(const Snapshot& snap, int destination) {
    for (const auto& warp : snap.warps)
        if (warp.destination == destination) return &warp;
    return nullptr;
}

const MonsterView* nearest_hostile(const Snapshot& snap) {
    const MonsterView* best = nullptr;
    float best_distance = 1e9f;
    for (const auto& monster : snap.monsters) {
        if (monster.hit_points <= 0 || monster.align != 0) continue;
        const float distance = distance_cells(snap.x, snap.y, monster.x, monster.y);
        const float score = monster.boss ? distance * 0.6f : distance;
        if (score < best_distance) { best_distance = score; best = &monster; }
    }
    return best;
}

int town_of_act(int act) {
    const int clamped = act < 0 ? 0 : act > 4 ? 4 : act;
    return d2d::rules::level_ids::kActTowns[std::size_t(clamped)];
}

int healer_npc(int act) {
    switch (act) {
    case 0: return d2d::rules::monster_ids::kAkara;
    case 1: return d2d::rules::monster_ids::kFara;
    case 2: return d2d::rules::monster_ids::kOrmus;
    case 3: return d2d::rules::monster_ids::kJamella;
    default: return d2d::rules::monster_ids::kMalah;
    }
}

int repair_npc(int act) {
    switch (act) {
    case 0: return d2d::rules::monster_ids::kCharsi;
    case 1: return d2d::rules::monster_ids::kFara;
    case 2: return d2d::rules::monster_ids::kHratli;
    case 3: return d2d::rules::monster_ids::kHalbu;
    default: return d2d::rules::monster_ids::kLarzuk;
    }
}

int potion_npc(int act) {
    switch (act) {
    case 0: return d2d::rules::monster_ids::kAkara;
    case 1: return d2d::rules::monster_ids::kDrognan;
    case 2: return d2d::rules::monster_ids::kAlkor;
    case 3: return d2d::rules::monster_ids::kJamella;
    default: return d2d::rules::monster_ids::kMalah;
    }
}

int identify_npc(int act) {
    switch (act) {
    case 0: return d2d::rules::monster_ids::kCampCain;
    case 1: return d2d::rules::monster_ids::kCainAct2;
    case 2: return d2d::rules::monster_ids::kCainAct3;
    case 3: return d2d::rules::monster_ids::kCainAct3;
    default: return d2d::rules::monster_ids::kCainAct3;
    }
}

int hire_npc(int act) {
    // Kashya is the hire NPC monster_ids.hpp names. Later acts' hire NPCs
    // are not in that header: the town routine skips hire there.
    return act == 0 ? d2d::rules::monster_ids::kKashya : -1;
}

int next_hop(int from_level, int to_level) {
    if (from_level == to_level) return to_level;
    const int from_act = d2d::rules::level_ids::act_of(from_level);
    const int to_act = d2d::rules::level_ids::act_of(to_level);
    if (from_act != to_act) return town_of_act(to_act);
    // Walk toward the destination id: later ids are usually deeper.
    if (to_level > from_level) return from_level + 1;
    return from_level - 1;
}

}  // namespace d2d::autopilot
