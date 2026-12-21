// SPDX-License-Identifier: GPL-3.0-or-later
// A frame's Crowd pointed at its units again after their lists moved.
#pragma once

#include "units.hpp"

#include <cstddef>
#include <functional>
#include <utility>
#include <vector>

namespace d2d::game {

// A crowd's monsters and pets by id, noted while its pointers hold, to point
// it at them again once the lists they live in have moved (Fight::world).
struct CrowdTrack {
    // `id_of`: a unit's Monster::id, -1 for one that stays put (a player, an NPC); the same for a held mark's unit.
    void note(const Crowd& crowd, const std::function<int(const UnitState*)>& id_of);
    // `crowd` with each noted unit at `unit_of(id)`, dropped where that's nullptr, and the held marks of `held_of(id)`.
    [[nodiscard]] Crowd again(const Crowd& crowd, const std::function<const UnitState*(int)>& unit_of,
                              const std::function<std::pair<const UnitState*, const bool*>(int)>& held_of) const;
    std::vector<std::pair<std::size_t, int>> slots;      // a unit's index in the crowd, its id
    std::vector<int> held;                               // each held mark's unit's id
};

}  // namespace d2d::game
