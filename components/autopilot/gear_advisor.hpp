// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <string>
#include <vector>

namespace d2d::game { struct World; }

namespace d2d::autopilot {

struct GearReading {
    float score = 0;
    int life = 0, find = 0, skills = 0, defense = 0, damage = 0;
    std::array<int, 4> resist{};
    // Standard cast, hit recovery and basic swing. Zero means no timing available.
    std::array<int, 3> speed{}, ticks{};
};

struct GearTip {
    std::string hero, slot, current, candidate, source, reason;
    GearReading before, after;
    float gain = 0;
    int required = 0; // future level, or zero for a current option
    bool merc = false;
    std::string recipient;
    int key = -1, body_slot = 0; // scan-local identity for single-item comparisons
};

[[nodiscard]] float timing_gain(const GearReading& before, const GearReading& after, bool caster);
[[nodiscard]] std::vector<GearTip> rank_gear(std::vector<GearTip> tips);
[[nodiscard]] std::vector<GearTip> advise_gear(const d2d::game::World& world);

}  // namespace d2d::autopilot
