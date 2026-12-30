// SPDX-License-Identifier: GPL-3.0-or-later
// The gear a person picked up, bought, wore or stashed: the autopilot doesn't sell, drop or use it up (d2d's own).
#pragma once

#include "gear_marks.hpp"
#include "protocol.hpp"

#include <cstdint>
#include <filesystem>

namespace d2d::d2s { struct Item; }

namespace d2d::game {

struct World;

struct ByHand : GearMarks {
    std::filesystem::path file;        // beside the lead's save; empty: not written
    int in_hand = -1;                  // the last item a person took into the hand, by its id

    [[nodiscard]] bool set_camp_lock(std::uint32_t print, bool enabled);
    [[nodiscard]] bool has(const d2d::d2s::Item& item) const;
};

// The lead's record, read as its game starts. A character without one has all the gear in its stash counted, if a
// person plays it (`played`).
void open_by_hand(World& world, bool played);
// Notes a command a person gave as `player_id`, before the World takes it.
void note_by_hand(World& world, int player_id, const Command& command);

}  // namespace d2d::game
