// SPDX-License-Identifier: GPL-3.0-or-later
// Getting there: which level comes next on the way to another (Levels.txt
// Vis, the lit waypoints, the portals standing), and the walk through one
// level's collision grid.
#pragma once

#include <world.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace d2d::autopilot {

using Spot = std::pair<float, float>;   // cells

// How a level leads to the next one.
struct Hop {
    enum class Kind { none, edge, warp, object, portal, waypoint, town_portal };
    Kind kind = Kind::none;
    int level = 0;        // where it leads
    int index = -1;       // a warp's or portal's index, an object's OperateFn
    float cost = 0;       // levels left to walk, this one in
    int onward = 0;       // the level after that one, 0 at the target
};

// Every level's walk to every other, as the act layouts link them.
class LevelGraph {
public:
    static constexpr int kLevels = 137;
    // Built again when the map seed or the difficulty changed.
    void refresh(const d2d::game::GameData& game_data);
    // Levels to walk from each level to `target`, kFar where it can't be walked.
    [[nodiscard]] const std::array<int, kLevels>& to(int target);
    [[nodiscard]] const std::vector<int>& from(int level) const;
    // Whether the way from `level` to `next` is over the map's edge, not a warp.
    [[nodiscard]] bool walks(int level, int next) const;
    // Drops the walks from `level` that have no open ground to cross on this
    // map; its neighbours are built for it. Once a level.
    void survey(const d2d::game::GameData& game_data, int level);
    // The quests' portals that stand now, each from a level to a level.
    void portals(std::vector<std::pair<int, int>> standing);
    static constexpr int kFar = 1000;

private:
    std::vector<std::pair<int, int>> portals_;
    std::array<std::vector<int>, kLevels> links_{}, walks_{};
    std::array<int, kLevels> distance_{};
    std::array<bool, kLevels> surveyed_{};
    int target_ = -1;
    std::uint32_t seed_ = 0;
    int difficulty_ = -1;
};

// The OperateFn of the object on `from_level` that leads to `to_level`, -1 none.
[[nodiscard]] int passage_object(int from_level, int to_level);

// The next step from the player's level to `target`. `can_leave`: a town
// portal may be opened here (a scroll or a charge, and the field). Not by the player's own portal to `shunned`, 0 any.
[[nodiscard]] Hop next_hop_to(d2d::game::World& world, LevelGraph& graph, int target, bool can_leave, int shunned = 0);
// The levels a hero goes through to `target` from the lit waypoint nearest it, `target` left out.
[[nodiscard]] std::vector<int> way_to(const d2d::game::World& world, LevelGraph& graph, int target);

// Whether the waypoint of `level` is lit in this difficulty.
[[nodiscard]] bool waypoint_lit(const d2d::game::World& world, int level);
[[nodiscard]] bool has_waypoint(const d2d::game::GameData& game_data, int level);
// Whether the waypoint here is a long way round on the way to `target`, and the next level has one of its own.
[[nodiscard]] bool waypoint_out_of_the_way(d2d::game::World& world, LevelGraph& graph, int target);

// A unit its DS1 places: an object's (by objects.txt Id) or a monster's
// (a MonStats row, or kSuperUnique + a SuperUniques row). Known before the
// rooms round it come up.
inline constexpr int kSuperUnique = 100000;
[[nodiscard]] std::optional<Spot> placed_object(const d2d::game::Level& level, int object_id);
// The room with the nearest of the level's placed objects of that id, of those not in `seen` yet; -1 none.
[[nodiscard]] int room_with_object(const d2d::game::Level& level, int object_id, const std::vector<bool>& seen, float near_x, float near_y);
[[nodiscard]] std::optional<Spot> placed_monster(const d2d::game::GameData& game_data, const d2d::game::Level& level, int monster);
[[nodiscard]] std::optional<Spot> placed_operate(const d2d::game::GameData& game_data, const d2d::game::Level& level, int operate_fn, float near_x, float near_y);

// A walk over one level's subtiles, for a player's footprint: closed doors
// cost more than floor, walls keep a little distance. Scratch buffers kept
// between calls.
class PathFinder {
public:
    struct Path {
        std::vector<Spot> points;        // cell spots, the start left out
        bool reached = false;            // else it ends at the spot nearest the goal
    };
    // To within `radius` cells of (goal_x, goal_y).
    [[nodiscard]] Path to_spot(const d2d::game::Level& level, float from_x, float from_y, float goal_x, float goal_y, float radius);
    // To where the game takes a player through `warp` (World::warp_close).
    [[nodiscard]] Path to_warp(const d2d::game::Level& level, float from_x, float from_y, const d2d::game::LevelWarp& warp);
    // To the nearest way across into `neighbour` (Level::nearby) that leads
    // on to `onward`, a level next to or a warp of that one (0: to the most of it).
    [[nodiscard]] Path to_edge(const d2d::game::Level& level, float from_x, float from_y, int neighbour, int onward = 0);
    // To the nearest spot from where a shot meets no wall to (goal_x, goal_y), within `range` cells of it.
    [[nodiscard]] Path to_shot(const d2d::game::Level& level, float from_x, float from_y, float goal_x, float goal_y, float range);
    // The teleport pad to step on first, where only pads lead to the goal: the fewest of them. None where a walk does,
    // or nothing does.
    struct Pad { Spot spot{}, other{}; };       // cells, and where it leads
    static constexpr float kPadReach = 0.65f;   // near enough to use one: a cell off can be another floor
    [[nodiscard]] std::optional<Pad> pad_towards(const d2d::game::GameData& game_data, const d2d::game::Level& level, float from_x, float from_y, float goal_x, float goal_y, float radius);
    // Spots to keep off for now (where a walk got stuck), each a cell wide.
    std::vector<Spot> avoid;
    // The scheduled hero shares one new search between combat and travel.
    class OnePlan {
    public:
        OnePlan(PathFinder& travel, PathFinder& attack, bool* shared = nullptr) : travel_(travel), attack_(attack) {
            travel_.spent_ = attack_.spent_ = shared ? shared : &spent_;
        }
        ~OnePlan() { travel_.spent_ = attack_.spent_ = nullptr; }
        OnePlan(const OnePlan&) = delete;
        OnePlan& operator=(const OnePlan&) = delete;
    private:
        PathFinder& travel_;
        PathFinder& attack_;
        bool spent_ = false;
    };

private:
    [[nodiscard]] Path search(const d2d::game::Level& level, float from_x, float from_y, float goal_x, float goal_y, int radius, const std::vector<std::uint8_t>* goals);
    std::vector<std::uint32_t> cost_, stamp_;
    std::vector<std::uint8_t> came_, open_;
    std::uint32_t round_ = 0;
    const d2d::game::Level* open_level_ = nullptr;
    std::uint64_t open_key_ = 0;
    bool* spent_ = nullptr;
};

// The shut door, gate or slime door a unit at that spot would bump into
// (Level::npcs), -1 none.
[[nodiscard]] int shut_door(const d2d::game::Level& level, float spot_x, float spot_y);

// Whether a straight walk (or, with `mask` kMissile, a shot) meets no wall.
inline constexpr std::uint16_t kWalkMask = 0x0c09, kMissileMask = 0x0804;
[[nodiscard]] bool clear_line(const d2d::game::Level& level, float from_x, float from_y, float to_x, float to_y, std::uint16_t mask);

}  // namespace d2d::autopilot
