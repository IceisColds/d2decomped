// SPDX-License-Identifier: GPL-3.0-or-later
// Walks the player along a PathFinder path with Move commands, opens the
// doors on it, and says when it makes no headway.
#pragma once

#include "route.hpp"

#include <protocol.hpp>
#include <world.hpp>

#include <cstddef>
#include <vector>

namespace d2d::autopilot {

// The acting player's learnt Teleport, where their level allows it; -1 none.
[[nodiscard]] int teleport_here(const d2d::game::World& world);

class Walker {
public:
    enum class State { walking, arrived, stuck };
    // To within `radius` cells of (goal_x, goal_y) on the player's level.
    // Arrived also where the nearest open spot to a walled-in goal is.
    State to(d2d::game::World& world, std::vector<d2d::game::Command>& commands, float goal_x, float goal_y, float radius);
    // Over the edge into `neighbour`.
    State over(d2d::game::World& world, std::vector<d2d::game::Command>& commands, int neighbour, int onward = 0);
    // Through warp `index` of this level (Level::warps).
    State through(d2d::game::World& world, std::vector<d2d::game::Command>& commands, int index);
    void reset();
    [[nodiscard]] bool has_path() const { return !path_.points.empty(); }
    // Whether the last path got all the way to its goal.
    [[nodiscard]] bool reached() const { return path_.reached; }
    // How far it is along the rest of the path.
    [[nodiscard]] float left() const;
    [[nodiscard]] PathFinder& finder() { return finder_; }
    // Whether it may Teleport along the path, for who has learnt it.
    void set_jumps(bool jumps, bool dash = false) { jumps_ = jumps; dash_ = dash; if (hemmed_ > 0) --hemmed_; if (standing_up_ > 0) --standing_up_; }
    // Whether the acting player has mana for one, `dash` or not.
    [[nodiscard]] bool can_jump(const d2d::game::World& world, bool dash) const;
    // A dash's hop has just found no spot to land on.
    [[nodiscard]] bool hemmed_in() const { return hemmed_ > 0; }
    // Hop after hop has got it nowhere: no dash for a while, whoever's in the way is fought.
    [[nodiscard]] bool going_nowhere() const { return standing_up_ > 0; }
    // Beset, off by Teleport to the clear spot furthest from everyone. Whether one was ordered, or just has been.
    bool hop_off(d2d::game::World& world, std::vector<d2d::game::Command>& commands);

private:
    State follow(d2d::game::World& world, std::vector<d2d::game::Command>& commands, int keep_off_warps_but);
    bool open_door(d2d::game::World& world, std::vector<d2d::game::Command>& commands);
    bool step_aside(d2d::game::World& world, std::vector<d2d::game::Command>& commands);
    bool jump(d2d::game::World& world, std::vector<d2d::game::Command>& commands);
    void count_hop(const d2d::game::World& world, bool onward);

    PathFinder finder_;
    PathFinder::Path path_;
    const d2d::game::Level* level_ = nullptr;
    float goal_x_ = 0, goal_y_ = 0, radius_ = 0;
    int neighbour_ = -1, onward_ = 0, warp_ = -1;
    std::size_t next_ = 0;                  // the path point the player's at
    std::size_t best_ = 0;                  // the furthest it got
    float sent_x_ = -1, sent_y_ = -1;       // the last Move
    float held_x_ = -1, held_y_ = -1;       // where someone stood in the way
    bool jumps_ = false, dash_ = false;
    int jump_wait_ = 0;                     // ticks till another Teleport's tried
    int hemmed_ = 0;                        // and till a dash that's hemmed in tries again
    int hops_ = 0, standing_up_ = 0;        // a dash's hops round (hops_x_, hops_y_), and ticks till it dashes again
    float hops_x_ = 0, hops_y_ = 0;
    const d2d::game::Level* hops_on_ = nullptr;
    int since_sent_ = 0, no_headway_ = 0, replans_ = 0, door_wait_ = 0, door_asks_ = 0, warp_tries_ = 0, edge_tries_ = 0;
};

}  // namespace d2d::autopilot
