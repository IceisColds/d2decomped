// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "gear_advisor.hpp"

#include <cstddef>
#include <string_view>

namespace d2d::autopilot {

// Keys are positions within a single scan, independent of save IDs and display names.
// Each hero and mercenary has a separate seat. A move can release a worn piece.
struct GearOffer {
    int seat = -1, item = -1, releases = -1;
    GearTip tip;
};

struct GearMove {
    GearTip tip;
    int after = 0; // one-based prerequisite step, zero for an initial spare
};

struct PartyPlan {
    std::vector<std::string> heroes;
    std::vector<GearMove> moves;
    std::string priority;
    bool shared = false;
};

[[nodiscard]] std::vector<GearMove> allocate_gear(const std::vector<GearOffer>& offers, int spares,
                                                   int item_count, int heroes, int priority = -1);
[[nodiscard]] PartyPlan plan_party_gear(const d2d::game::World& world, std::string_view priority = {});

}  // namespace d2d::autopilot
