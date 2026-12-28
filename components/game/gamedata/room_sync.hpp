// SPDX-License-Identifier: GPL-3.0-or-later
// Internal state shared with the ordered layer regression test.
#pragma once

#include "level.hpp"

#include <room_tiles.hpp>

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace d2d::game {

struct Spawning;

// A level next door's rooms up as camp_rooms laid them (in the laying level's
// tiles), kept while they are the same rooms in the same order.
struct NextDoorLay {
    std::vector<std::size_t> came_up;                   // its rooms up (room indices), as they came up
    std::vector<d2d::drlg::BuiltRoom> rooms;            // laid, list order, shares indexing `rooms`
    std::vector<std::size_t> room_ids;                  // each one's room index in its level
};

// One side's rooms up as relevel last laid them: the server's (Level::picks
// and collision) or the client's (Level::drawn).
struct LaySide {
    // A replayable client prefix started with every outside room present,
    // in exactly this order. Keep the immutable inputs separate from the
    // copies in RoomLayer (sharing rolls their seeds and re-picks tiles).
    bool replayable = false;
    std::vector<std::shared_ptr<const NextDoorLay>> sources;
    std::vector<std::size_t> outside_steps;
    std::optional<d2d::drlg::RoomLayer> layer;          // the level's rooms, then those next door
    std::vector<std::size_t> order;                     // the level's up, list indices, as they came up
    std::vector<std::pair<const Level*, std::size_t>> outside;   // each layer room past own(): its level (the camp's: the town), its room
    std::vector<Level::Near> origins;                   // where each one's level sits (camp_rooms)
    std::vector<std::size_t> live;                      // Level::rooms indices whose cells it laid last
};

// The rooms next door up (camp_rooms), each with its level and room, its step and where its level sits.
struct NextDoorRooms {
    std::vector<std::shared_ptr<const NextDoorLay>> sources;
    std::vector<d2d::drlg::BuiltRoom> rooms;            // shares indexing `rooms`
    std::vector<std::size_t> steps;
    std::vector<Level::Near> origins;
    std::vector<std::pair<const Level*, std::size_t>> ids;
};

enum class RoomSync { unchanged, extended, rebuilt };

RoomSync sync_side(const Level& level, LaySide& side, const std::vector<std::size_t>& order, const NextDoorRooms& next,
                   const Spawning* spawning, std::vector<std::string>& notes, bool client);

}  // namespace d2d::game
