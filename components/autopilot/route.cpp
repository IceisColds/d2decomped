// SPDX-License-Identifier: GPL-3.0-or-later
#include "route.hpp"

#include <level.hpp>
#include <level_ids.hpp>
#include <object_ids.hpp>
#include <outdoor_data.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <queue>
#include <string>
#include <utility>

namespace d2d::autopilot {

namespace {

namespace level_ids = d2d::rules::level_ids;
namespace operate_fn = d2d::rules::operate_fn;
using d2d::game::Level;
using d2d::game::World;

// The ways between levels Levels.txt's Vis doesn't hold: an object's
// OperateFn (object_ids.hpp). The quests' portals are LevelGraph::portals.
struct Passage { int from = 0, to = 0, operate = -1; };
constexpr std::array kPassages{
    Passage{ level_ids::kPalaceCellarLevel3, level_ids::kArcaneSanctuary, operate_fn::kSanctuaryPortal },
    Passage{ level_ids::kArcaneSanctuary, level_ids::kPalaceCellarLevel3, operate_fn::kSanctuaryPortal },
    Passage{ 102, level_ids::kPandemoniumFortress, operate_fn::kHellgate },
    Passage{ 120, 128, operate_fn::kAncientsDoor },
    Passage{ 131, 132, operate_fn::kBaalsPortal },
};

const std::vector<int> kNowhere;

Spot spot_at(const d2d::drlg::Unit& unit) { return { (float(unit.x) + 0.5f) / 5, (float(unit.y) + 0.5f) / 5 }; }

bool operates(const d2d::game::GameData& game_data, const d2d::drlg::Unit& unit, int operate_fn) {
    if (unit.type != 2 || !game_data.builder) return false;
    const auto row = game_data.builder->obj_row.find(std::to_string(unit.id));
    return row != game_data.builder->obj_row.end() && std::atoi(std::string(game_data.builder->objects.get(row->second, "OperateFn")).c_str()) == operate_fn;
}

}  // namespace

int passage_object(int from_level, int to_level) {
    for (const auto& passage : kPassages)
        if (passage.from == from_level && passage.to == to_level) return passage.operate;
    return -1;
}

void LevelGraph::refresh(const d2d::game::GameData& game_data) {
    if (game_data.map_seed == seed_ && game_data.difficulty == difficulty_) return;
    seed_ = game_data.map_seed;
    difficulty_ = game_data.difficulty;
    target_ = -1;
    for (auto& link : links_) link.clear();
    for (auto& walk : walks_) walk.clear();
    surveyed_.fill(false);
    if (!game_data.builder) return;
    for (int level = 1; level < kLevels; ++level) {
        const auto [vis, warp] = d2d::drlg::level_vis(game_data.builder->levels, game_data.layouts.layout_of(level), level);
        auto& link = links_[std::size_t(level)];
        for (std::size_t slot = 0; slot < vis.size(); ++slot) {
            const int next = vis[slot];
            if (next <= 0 || next >= kLevels) continue;
            if (!std::ranges::contains(link, next)) link.push_back(next);
            if (warp[slot] < 0) walks_[std::size_t(level)].push_back(next);
        }
    }
    // The Summit's stairs are an object's; the Throne's way down is Baal's portal.
    for (const auto& passage : kPassages)
        if (auto& link = links_[std::size_t(passage.from)]; !std::ranges::contains(link, passage.to)) link.push_back(passage.to);
    // Back down from the Summit is shut while its Ancients stand (FUN_0058d090), in every new game. Heroes done with the
    // Keep went that way to earn gold, and stood on the stairs for two minutes of every fifteen.
    std::erase(links_[std::size_t(level_ids::kArreatSummit)], level_ids::kAncientsWay);
}

void LevelGraph::portals(std::vector<std::pair<int, int>> standing) {
    if (standing == portals_) return;
    portals_ = std::move(standing);
    target_ = -1;
}

bool LevelGraph::walks(int level, int next) const {
    return level > 0 && level < kLevels && std::ranges::contains(walks_[std::size_t(level)], next);
}

const std::vector<int>& LevelGraph::from(int level) const {
    return level > 0 && level < kLevels ? links_[std::size_t(level)] : kNowhere;
}

const std::array<int, LevelGraph::kLevels>& LevelGraph::to(int target) {
    if (target == target_) return distance_;
    target_ = target;
    distance_.fill(kFar);
    if (target <= 0 || target >= kLevels) return distance_;
    distance_[std::size_t(target)] = 0;
    // Bellman's way: the graph is small, its links go one way.
    for (bool changed = true; changed;) {
        changed = false;
        for (int level = 1; level < kLevels; ++level)
            for (const int next : links_[std::size_t(level)])
                if (const int through = distance_[std::size_t(next)] + 1; through < distance_[std::size_t(level)]) {
                    distance_[std::size_t(level)] = through;
                    changed = true;
                }
        for (const auto& [level, next] : portals_)
            if (const int through = distance_[std::size_t(next)] + 1; through < distance_[std::size_t(level)]) {
                distance_[std::size_t(level)] = through;
                changed = true;
            }
    }
    return distance_;
}

bool has_waypoint(const d2d::game::GameData& game_data, int level) { return d2d::game::waypoint_index(game_data, level) >= 0; }

bool waypoint_lit(const World& world, int level) {
    const int index = d2d::game::waypoint_index(*world.game_data, level);
    // An assistant still buys wards for the shared route. A traveller
    // must own the waypoint at their own active difficulty.
    const auto& traveller = world.actor->offline_follower && !world.split_levels ? world.lead() : *world.actor;
    const auto& header = traveller.character.header;
    return index >= 0 && header.waypoint(std::clamp(header.active_difficulty(), 0, 2), index);
}

std::vector<int> way_to(const World& world, LevelGraph& graph, int target) {
    const auto& distance = graph.to(target);
    int here = 0;
    for (const auto& act_levels : world.game_data->waypoint_levels)
        for (const auto& entry : act_levels)
            if (const int level = entry.level; level > 0 && level < LevelGraph::kLevels && waypoint_lit(world, level)
                && distance[std::size_t(level)] < (here > 0 ? distance[std::size_t(here)] : LevelGraph::kFar)) here = level;
    std::vector<int> way;
    while (here > 0 && here != target) {
        way.push_back(here);
        int next = 0;
        for (const int other : graph.from(here))
            if (distance[std::size_t(other)] < distance[std::size_t(here)]) next = other;
        here = next;
    }
    return way;
}

Hop next_hop_to(World& world, LevelGraph& graph, int target, bool can_leave, int shunned) {
    Hop best;
    if (!world.level || world.level->id == target) return best;
    const int here = world.level->id;
    // Where the portal in `slot` leads, 0 nowhere.
    const auto leads_to = [&](std::size_t slot) {
        const auto& twin = world.portal[slot ^ 1U];
        const int leads = slot == 6 ? level_ids::kDurielsLair : slot == 2 ? level_ids::kTristram : twin.level ? twin.level->id : 0;
        return leads < LevelGraph::kLevels ? leads : 0;
    };
    std::vector<std::pair<int, int>> standing;
    for (std::size_t slot = 2; slot < world.portal.size(); ++slot)
        if (const auto* level = world.portal[slot].level; level && level->id > 0 && level->id < LevelGraph::kLevels && leads_to(slot) > 0)
            standing.emplace_back(level->id, leads_to(slot));
    graph.portals(std::move(standing));
    graph.survey(*world.game_data, here);
    const auto& distance = graph.to(target);
    const auto offer = [&](Hop::Kind kind, int level, int index, float cost) {
        if (cost < float(LevelGraph::kFar) && (best.kind == Hop::Kind::none || cost < best.cost)) best = { kind, level, index, cost };
    };
    for (const int next : graph.from(here)) {
        const float cost = 1.f + float(distance[std::size_t(next)]);
        const auto warp = std::ranges::find(world.level->warps, next, &d2d::game::LevelWarp::destination);
        if (const int operate = passage_object(here, next); operate >= 0) offer(Hop::Kind::object, next, operate, cost);
        else if (warp != world.level->warps.end()) offer(Hop::Kind::warp, next, int(warp - world.level->warps.begin()), cost);
        else if (graph.walks(here, next)) offer(Hop::Kind::edge, next, -1, cost);
    }
    float by_waypoint = float(LevelGraph::kFar);
    int lit = 0;
    for (const auto& act_levels : world.game_data->waypoint_levels)
        for (const auto& entry : act_levels)
            if (const int level = entry.level; level > 0 && level < LevelGraph::kLevels && level != here && waypoint_lit(world, level)
                && float(distance[std::size_t(level)]) < by_waypoint) {
                by_waypoint = float(distance[std::size_t(level)]);
                lit = level;
            }
    // The portals standing on this level: the player's own, the quests' red ones, the followers'. The last of them counts
    // too: the leader of eight went home by the eighth's, never saw its other end, and walked back from the waypoint.
    for (std::size_t slot = 0; slot < world.portal.size(); ++slot) {
        if (world.portal[slot].level != world.level) continue;
        const int leads = leads_to(slot);
        if (leads <= 0 || (slot < 2 && leads == shunned)) continue;
        // From a town its waypoint leads on, as it does after a portal still to be cast.
        const float onward = std::min(float(distance[std::size_t(leads)]), std::ranges::contains(level_ids::kActTowns, leads) ? by_waypoint : float(LevelGraph::kFar));
        offer(Hop::Kind::portal, leads, int(slot), 0.5f + onward);
    }
    if (best.kind != Hop::Kind::none && best.level != target)
        for (const int next : graph.from(best.level))
            if (distance[std::size_t(next)] < distance[std::size_t(best.level)]) best.onward = next;
    if (lit > 0 && has_waypoint(*world.game_data, here) && waypoint_lit(world, here)) offer(Hop::Kind::waypoint, lit, -1, 1.2f + by_waypoint);
    // A portal for a return to town, even from the level next to it: that may
    // be a long walk. Charge an extra hop for a detour via its waypoint.
    const int town = level_ids::kActTowns[std::size_t(level_ids::act_of(here))];
    if (can_leave && here != town) {
        const float from_town = std::min(float(distance[std::size_t(town)]), lit > 0 ? by_waypoint : float(LevelGraph::kFar));
        offer(Hop::Kind::town_portal, town, -1, (target == town ? 0.9f : 2.f) + from_town);
    }
    return best;
}

std::optional<Spot> placed_object(const Level& level, int object_id) {
    for (const auto& unit : level.units)
        if (unit.type == 2 && unit.id == object_id) return Spot{ (float(unit.x) + 0.5f) / 5, (float(unit.y) + 0.5f) / 5 };
    return std::nullopt;
}

int room_with_object(const Level& level, int object_id, const std::vector<bool>& seen, float near_x, float near_y) {
    int nearest = -1;
    float nearest_off = std::numeric_limits<float>::max();
    for (const auto& unit : level.units) {
        if (unit.type != 2 || unit.id != object_id) continue;
        const float spot_x = (float(unit.x) + 0.5f) / 5, spot_y = (float(unit.y) + 0.5f) / 5;
        const float off = std::hypot(spot_x - near_x, spot_y - near_y);
        if (off >= nearest_off) continue;
        const auto room = std::ranges::find_if(level.rooms, [&](const auto& area) {
            return spot_x >= float(area.x) && spot_y >= float(area.y) && spot_x < float(area.x + area.width) && spot_y < float(area.y + area.height); });
        if (room == level.rooms.end() || seen[std::size_t(room - level.rooms.begin())]) continue;
        nearest = int(room - level.rooms.begin());
        nearest_off = off;
    }
    return nearest;
}

std::optional<Spot> placed_monster(const d2d::game::GameData& game_data, const Level& level, int monster) {
    const int wanted = monster >= kSuperUnique ? int(game_data.monsters.types.size()) + monster - kSuperUnique : monster;
    for (const auto& unit : level.units)
        if (unit.type == 1 && unit.id == wanted) return Spot{ (float(unit.x) + 0.5f) / 5, (float(unit.y) + 0.5f) / 5 };
    return std::nullopt;
}

std::optional<Spot> placed_operate(const d2d::game::GameData& game_data, const Level& level, int operate_fn, float near_x, float near_y) {
    std::optional<Spot> best;
    float best_distance = std::numeric_limits<float>::max();
    for (const auto& unit : level.units) {
        if (!operates(game_data, unit, operate_fn)) continue;
        const auto [spot_x, spot_y] = spot_at(unit);
        if (const float distance = std::hypot(spot_x - near_x, spot_y - near_y); distance < best_distance) {
            best_distance = distance;
            best = Spot{ spot_x, spot_y };
        }
    }
    return best;
}

bool clear_line(const Level& level, float from_x, float from_y, float to_x, float to_y, std::uint16_t mask) {
    const float length = std::hypot(to_x - from_x, to_y - from_y);
    const int steps = std::max(int(length / 0.15f), 1);
    const bool walk = mask != kMissileMask;
    for (int step = 1; step <= steps; ++step) {
        const float part = float(step) / float(steps);
        const float spot_x = from_x + (to_x - from_x) * part, spot_y = from_y + (to_y - from_y) * part;
        if (walk ? level.unit_blocked(spot_x, spot_y, mask) : level.blocked(spot_x, spot_y, mask)) return false;
    }
    return true;
}

PathFinder::Path PathFinder::to_spot(const Level& level, float from_x, float from_y, float goal_x, float goal_y, float radius) {
    const int reach = std::max(int(radius * 5), 0);
    // After a shared crossing, a follower may still be on the previous
    // map. Start there instead of clamping the start to this map's edge.
    if (!level.inside(from_x, from_y) && level.inside(goal_x, goal_y)) {
        for (const auto& side : level.nearby) {
            const float shift_x = float(side.dx), shift_y = float(side.dy);
            if (!side.level->inside(from_x - shift_x, from_y - shift_y)) continue;
            PathFinder approach;
            for (const auto& [spot_x, spot_y] : avoid)
                approach.avoid.emplace_back(spot_x - shift_x, spot_y - shift_y);
            auto path = approach.to_edge(*side.level, from_x - shift_x, from_y - shift_y, level.id, 0);
            if (!path.reached || path.points.empty()) return {};
            for (auto& [spot_x, spot_y] : path.points) {
                spot_x += shift_x;
                spot_y += shift_y;
            }
            const auto [start_x, start_y] = path.points.back();
            if (!level.inside(start_x, start_y)) return {};
            const auto rest = search(level, start_x, start_y, goal_x, goal_y, reach, nullptr);
            path.points.insert(path.points.end(), rest.points.begin(), rest.points.end());
            path.reached = rest.reached;
            return path;
        }
    }
    return search(level, from_x, from_y, goal_x, goal_y, reach, nullptr);
}

// d2d's own: the leader stopped where the floor did, for one Arcane Sanctuary in four has the Summoner on an arm
// only pads lead along, and a party began 149 new games on such a map. A pad's other is found as World::operate does
// (FUN_00581bf0): one of its row in its room, else in a room near it.
std::optional<PathFinder::Pad> PathFinder::pad_towards(const d2d::game::GameData& game_data, const Level& level, float from_x, float from_y, float goal_x, float goal_y, float radius) {
    struct Placed { int row = 0, room = -1; Spot spot{}; bool seen = false; };
    std::vector<Placed> pads;
    for (const auto& unit : level.units) {
        if (!operates(game_data, unit, operate_fn::kTeleportPad)) continue;
        const auto spot = spot_at(unit);
        pads.push_back({ unit.id, d2d::game::room_of(level, spot.first, spot.second), spot });
    }
    if (pads.empty()) return std::nullopt;
    const auto other_of = [&](std::size_t pad) {
        const auto in_room = [&](int room) {
            for (std::size_t index = 0; index < pads.size(); ++index)
                if (index != pad && pads[index].row == pads[pad].row && pads[index].room == room) return int(index);
            return -1;
        };
        int other = in_room(pads[pad].room);
        for (const auto& [room_level, room] : d2d::game::near_rooms(game_data, level, pads[pad].spot.first, pads[pad].spot.second))
            if (other < 0 && room_level == &level && room != pads[pad].room) other = in_room(room);
        return other;
    };
    const int width = level.ds1.width() * 5, height = level.ds1.height() * 5, reach = int(kPadReach * 5);
    // Whether the last search, which found no way to the goal and so went everywhere it could, got to the pad.
    const auto walked_to = [&](const Spot& spot) {
        const int mid_x = int(spot.first * 5), mid_y = int(spot.second * 5);
        for (int sub_y = std::max(mid_y - reach, 0); sub_y <= std::min(mid_y + reach, height - 1); ++sub_y)
            for (int sub_x = std::max(mid_x - reach, 0); sub_x <= std::min(mid_x + reach, width - 1); ++sub_x)
                if ((sub_x - mid_x) * (sub_x - mid_x) + (sub_y - mid_y) * (sub_y - mid_y) <= reach * reach
                    && stamp_[std::size_t(sub_y) * std::size_t(width) + std::size_t(sub_x)] == round_) return true;
        return false;
    };
    struct Stand { Spot spot{}; std::optional<Pad> first; };
    std::vector<Stand> stands{ { { from_x, from_y }, std::nullopt } };
    for (std::size_t next = 0; next < stands.size(); ++next) {
        const auto stand = stands[next];
        if (search(level, stand.spot.first, stand.spot.second, goal_x, goal_y, std::max(int(radius * 5), 0), nullptr).reached) return stand.first;
        for (std::size_t pad = 0; pad < pads.size(); ++pad) {
            if (pads[pad].seen || !walked_to(pads[pad].spot)) continue;
            pads[pad].seen = true;
            const int other = other_of(pad);
            if (other < 0 || pads[std::size_t(other)].seen) continue;
            pads[std::size_t(other)].seen = true;
            const Pad used{ pads[pad].spot, pads[std::size_t(other)].spot };
            stands.push_back({ level.nearest_free(used.other.first, used.other.second), stand.first ? stand.first : used });
        }
    }
    return std::nullopt;
}

PathFinder::Path PathFinder::to_warp(const Level& level, float from_x, float from_y, const d2d::game::LevelWarp& warp) {
    const int width = level.ds1.width() * 5, height = level.ds1.height() * 5;
    std::vector<std::uint8_t> goals(std::size_t(width) * std::size_t(height), 0);
    const int warp_x = int(warp.unit_x * 5), warp_y = int(warp.unit_y * 5);
    for (int sub_y = std::max(warp_y - 12, 0); sub_y < std::min(warp_y + 12, height); ++sub_y)
        for (int sub_x = std::max(warp_x - 12, 0); sub_x < std::min(warp_x + 12, width); ++sub_x)
            if (World::warp_close(warp, (float(sub_x) + 0.5f) / 5, (float(sub_y) + 0.5f) / 5)) goals[std::size_t(sub_y) * std::size_t(width) + std::size_t(sub_x)] = 1;
    return search(level, from_x, from_y, warp.unit_x, warp.unit_y, -1, &goals);
}

namespace {

bool opens(const d2d::game::Npc& object) { return object.root == "objects" && (object.door || World::is_door(object.operate_fn)); }

std::uint16_t walk_at(const Level& level, int sub_x, int sub_y) {
    const int width = level.ds1.width() * 5, height = level.ds1.height() * 5;
    return sub_x < 0 || sub_y < 0 || sub_x >= width || sub_y >= height ? std::uint16_t(0) : level.walk[std::size_t(sub_y) * std::size_t(width) + std::size_t(sub_x)];
}

// The level's collision with every shut door a door's bit: a gate and the
// Maggot Lair's slime doors are stamped as plain objects.
std::vector<std::uint16_t> ground_of(const Level& level) {
    auto ground = level.walk;
    const int width = level.ds1.width() * 5, height = level.ds1.height() * 5;
    for (const auto& object : level.npcs) {
        if (!opens(object)) continue;
        const int left = int(object.x * 5) - object.size_x / 2, top = int(object.y * 5) - object.size_y / 2;
        for (int sub_y = std::max(top, 0); sub_y < std::min(top + object.size_y, height); ++sub_y)
            for (int sub_x = std::max(left, 0); sub_x < std::min(left + object.size_x, width); ++sub_x)
                if (auto& cell = ground[std::size_t(sub_y) * std::size_t(width) + std::size_t(sub_x)]; cell & object.stamp) cell = std::uint16_t((cell & ~object.stamp) | 0x0800);
    }
    return ground;
}

struct Crossing { int sub_x, sub_y, step_x, step_y; };     // a subtile by the edge, and the step over it

float centre(int subtile) { return (float(subtile) + 0.5f) / 5; }

// Every subtile a unit can step from `level` over into its neighbour by.
std::vector<Crossing> crossings(const Level& level, const Level::Near& beside) {
    std::vector<Crossing> found;
    const int width = level.ds1.width() * 5, height = level.ds1.height() * 5;
    const auto look = [&](int sub_x, int sub_y, int step_x, int step_y) {
        const float over_x = centre(sub_x + step_x), over_y = centre(sub_y + step_y);
        if (beside.level->inside(over_x - float(beside.dx), over_y - float(beside.dy)) && !level.unit_blocked(centre(sub_x), centre(sub_y), 0x0409) && !level.unit_blocked(over_x, over_y, 0x0409))
            found.push_back({ sub_x, sub_y, step_x, step_y });
    };
    for (int sub_y = 0; sub_y < height; ++sub_y) { look(0, sub_y, -1, 0); look(width - 1, sub_y, 1, 0); }
    for (int sub_x = 0; sub_x < width; ++sub_x) { look(sub_x, 0, 0, -1); look(sub_x, height - 1, 0, 1); }
    return found;
}

const Level::Near* beside(const Level& level, int neighbour) {
    const auto found = std::ranges::find_if(level.nearby, [&](const auto& entry) { return entry.level->id == neighbour; });
    return found == level.nearby.end() ? nullptr : &*found;
}

// A level's open ground in connected pieces: each subtile's piece, 0 for walls.
struct Pieces {
    explicit Pieces(const Level& level) : width(level.ds1.width() * 5), height(level.ds1.height() * 5), piece(std::size_t(width) * std::size_t(height), 0), sizes(1, 0) {
        std::vector<std::pair<int, int>> open;
        std::vector<std::uint8_t> walls(piece.size());
        const auto ground = ground_of(level);
        const auto shut = [&](int sub_x, int sub_y) {
            if (sub_x >= 0 && sub_y >= 0 && sub_x < width && sub_y < height) return (ground[at(sub_x, sub_y)] & 0x0409) != 0;
            return level.blocked(centre(sub_x), centre(sub_y), 0x0409);
        };
        for (int sub_y = 0; sub_y < height; ++sub_y)
            for (int sub_x = 0; sub_x < width; ++sub_x)
                walls[at(sub_x, sub_y)] = shut(sub_x, sub_y) || shut(sub_x - 1, sub_y) || shut(sub_x + 1, sub_y) || shut(sub_x, sub_y - 1) || shut(sub_x, sub_y + 1);
        for (int sub_y = 0; sub_y < height; ++sub_y)
            for (int sub_x = 0; sub_x < width; ++sub_x) {
                if (walls[at(sub_x, sub_y)] || piece[at(sub_x, sub_y)] != 0) continue;
                const int name = int(sizes.size());
                sizes.push_back(0);
                piece[at(sub_x, sub_y)] = name;
                open.assign(1, { sub_x, sub_y });
                while (!open.empty()) {
                    const auto [here_x, here_y] = open.back();
                    open.pop_back();
                    ++sizes.back();
                    for (int next_y = std::max(here_y - 1, 0); next_y <= std::min(here_y + 1, height - 1); ++next_y)
                        for (int next_x = std::max(here_x - 1, 0); next_x <= std::min(here_x + 1, width - 1); ++next_x)
                            if (!walls[at(next_x, next_y)] && piece[at(next_x, next_y)] == 0) { piece[at(next_x, next_y)] = name; open.emplace_back(next_x, next_y); }
                }
            }
    }
    [[nodiscard]] std::size_t at(int sub_x, int sub_y) const { return std::size_t(sub_y) * std::size_t(width) + std::size_t(sub_x); }
    [[nodiscard]] int of(float spot_x, float spot_y) const {
        const int sub_x = int(std::floor(spot_x * 5)), sub_y = int(std::floor(spot_y * 5));
        return sub_x < 0 || sub_y < 0 || sub_x >= width || sub_y >= height ? 0 : piece[at(sub_x, sub_y)];
    }
    int width, height;
    std::vector<int> piece, sizes;
};

// The pieces of `level` that lead on to `onward`; with none, the biggest.
std::vector<int> leading(const Level& level, const Pieces& pieces, int onward) {
    std::vector<int> good;
    if (onward > 0) {
        for (const auto& warp : level.warps)
            if (warp.destination == onward)
                if (const auto spot = World::warp_arrival(level, warp.unit_x, warp.unit_y)) good.push_back(pieces.of(spot->first, spot->second));
        if (const auto* next = beside(level, onward))
            for (const auto& cross : crossings(level, *next)) good.push_back(pieces.of(centre(cross.sub_x), centre(cross.sub_y)));
    }
    if (good.empty()) good.push_back(int(std::ranges::max_element(pieces.sizes) - pieces.sizes.begin()));
    return good;
}

}  // namespace

// Levels.txt's Vis has the Spider Forest next to both the Great Marsh and the
// Flayer Jungle; which of them it really opens on is the map's to say.
void LevelGraph::survey(const d2d::game::GameData& game_data, int level) {
    if (level <= 0 || level >= kLevels || surveyed_[std::size_t(level)]) return;
    surveyed_[std::size_t(level)] = true;
    for (const int next : walks_[std::size_t(level)]) static_cast<void>(game_data.level(next));
    const Level* ground = game_data.level(level);
    if (!ground) return;
    const auto closed = [&](int next) {
        if (!std::ranges::contains(walks_[std::size_t(level)], next) || passage_object(level, next) >= 0) return false;
        const auto* other = beside(*ground, next);
        return !other || crossings(*ground, *other).empty();
    };
    if (std::erase_if(links_[std::size_t(level)], closed) > 0) target_ = -1;
    std::erase_if(walks_[std::size_t(level)], [&](int next) { return !std::ranges::contains(links_[std::size_t(level)], next); });
}

int shut_door(const Level& level, float spot_x, float spot_y) {
    const int sub_x = int(spot_x * 5), sub_y = int(spot_y * 5);
    for (std::size_t npc = 0; npc < level.npcs.size(); ++npc) {
        const auto& object = level.npcs[npc];
        if (!opens(object)) continue;
        const int left = int(object.x * 5) - object.size_x / 2, top = int(object.y * 5) - object.size_y / 2;
        if (sub_x < left - 1 || sub_y < top - 1 || sub_x > left + object.size_x || sub_y > top + object.size_y) continue;
        if (walk_at(level, int(object.x * 5), int(object.y * 5)) & object.stamp) return int(npc);
    }
    return -1;
}

PathFinder::Path PathFinder::to_edge(const Level& level, float from_x, float from_y, int neighbour, int onward) {
    const auto* next = beside(level, neighbour);
    if (!next) return {};
    const int width = level.ds1.width() * 5, height = level.ds1.height() * 5;
    const auto ways = crossings(level, *next);
    if (ways.empty()) return {};
    const Pieces pieces(*next->level);
    auto good = leading(*next->level, pieces, onward);
    std::vector<std::uint8_t> goals(std::size_t(width) * std::size_t(height), 0);
    const auto spot_of = [&](const Crossing& way) { return std::size_t(way.sub_y) * std::size_t(width) + std::size_t(way.sub_x); };
    const auto lands = [&](const Crossing& way) { return pieces.of(centre(way.sub_x + way.step_x) - float(next->dx), centre(way.sub_y + way.step_y) - float(next->dy)); };
    for (const auto& way : ways)
        if (std::ranges::contains(good, lands(way))) goals[spot_of(way)] = 1;
    auto path = search(level, from_x, from_y, from_x, from_y, -1, &goals);
    if (!path.reached && onward == 0) {                  // no further to go: any of it will do
        good.clear();
        for (const auto& way : ways) { good.push_back(lands(way)); goals[spot_of(way)] = 1; }
        path = search(level, from_x, from_y, from_x, from_y, -1, &goals);
    }
    if (!path.reached) return {};
    const auto [edge_x, edge_y] = path.points.empty() ? Spot{ from_x, from_y } : path.points.back();
    const std::size_t edge = std::size_t(int(edge_y * 5)) * std::size_t(width) + std::size_t(int(edge_x * 5));
    const auto way = std::ranges::find_if(ways, [&](const Crossing& cross) { return spot_of(cross) == edge && std::ranges::contains(good, lands(cross)); });
    if (way == ways.end()) return {};
    // Over the edge, and a little on while nothing's in the way.
    for (int step = 1; step <= 5; ++step) {
        const float over_x = centre(way->sub_x + way->step_x * step), over_y = centre(way->sub_y + way->step_y * step);
        if (level.unit_blocked(over_x, over_y, 0x0409)) break;
        path.points.emplace_back(over_x, over_y);
    }
    return path;
}

PathFinder::Path PathFinder::to_shot(const Level& level, float from_x, float from_y, float goal_x, float goal_y, float range) {
    const int width = level.ds1.width() * 5, height = level.ds1.height() * 5;
    if (width <= 0 || height <= 0 || !level.inside(from_x, from_y)) return {};
    std::vector<std::uint8_t> goals(std::size_t(width) * std::size_t(height), 0);
    const int middle_x = int(goal_x * 5), middle_y = int(goal_y * 5), reach = int(range * 5);
    static constexpr std::array<std::pair<int, int>, 5> kBeside{ { { 0, 0 }, { 2, 0 }, { -2, 0 }, { 0, 2 }, { 0, -2 } } };
    for (int sub_y = std::max(middle_y - reach, 0); sub_y <= std::min(middle_y + reach, height - 1); ++sub_y)
        for (int sub_x = std::max(middle_x - reach, 0); sub_x <= std::min(middle_x + reach, width - 1); ++sub_x) {
            const int off_x = sub_x - middle_x, off_y = sub_y - middle_y;
            if (off_x * off_x + off_y * off_y > reach * reach || level.unit_blocked(centre(sub_x), centre(sub_y), kWalkMask)) continue;
            // From beside it too: a walk ends up to two subtiles off, and there the rock was in the way again.
            if (std::ranges::all_of(kBeside, [&](const auto& beside) {
                    const float from_there_x = centre(sub_x + beside.first), from_there_y = centre(sub_y + beside.second);
                    return level.unit_blocked(from_there_x, from_there_y, kWalkMask) || clear_line(level, from_there_x, from_there_y, goal_x, goal_y, kMissileMask); }))
                goals[std::size_t(sub_y) * std::size_t(width) + std::size_t(sub_x)] = 1;
        }
    auto path = search(level, from_x, from_y, from_x, from_y, -1, &goals);
    return path.reached ? path : Path{};
}

PathFinder::Path PathFinder::search(const Level& level, float from_x, float from_y, float goal_x, float goal_y, int radius, const std::vector<std::uint8_t>* goals) {
    if (spent_) {
        if (*spent_) return {};
        *spent_ = true;
    }
    Path path;
    const int width = level.ds1.width() * 5, height = level.ds1.height() * 5;
    const std::size_t count = std::size_t(std::max(width, 0)) * std::size_t(std::max(height, 0));
    if (count == 0 || level.walk.size() < count) return path;
    if (cost_.size() < count) { cost_.resize(count); stamp_.resize(count, 0); came_.resize(count); }
    open_.assign(count, 0);
    ++round_;
    // What each subtile costs: 0 blocked, 1 a door, 2 by a wall, 3 open.
    const auto index_of = [&](int sub_x, int sub_y) { return std::size_t(sub_y) * std::size_t(width) + std::size_t(sub_x); };
    const auto ground = ground_of(level);
    const auto raw = [&](int sub_x, int sub_y) -> std::uint16_t {
        if (sub_x >= 0 && sub_y >= 0 && sub_x < width && sub_y < height) return ground[index_of(sub_x, sub_y)];
        return level.blocked(centre(sub_x), centre(sub_y), 0x0409) ? std::uint16_t(1) : std::uint16_t(0);         // the neighbour's
    };
    const auto kind = [&](int sub_x, int sub_y) -> std::uint8_t {
        auto& seen = open_[index_of(sub_x, sub_y)];
        if (seen != 0) return std::uint8_t(seen - 1);
        const auto cross = std::uint16_t(raw(sub_x, sub_y) | raw(sub_x - 1, sub_y) | raw(sub_x + 1, sub_y) | raw(sub_x, sub_y - 1) | raw(sub_x, sub_y + 1));
        std::uint8_t out = 3;
        if (cross & 0x0409) out = 0;
        else if (cross & 0x0800) out = 1;
        else if ((raw(sub_x - 2, sub_y) | raw(sub_x + 2, sub_y) | raw(sub_x, sub_y - 2) | raw(sub_x, sub_y + 2) | raw(sub_x - 1, sub_y - 1)
                  | raw(sub_x + 1, sub_y - 1) | raw(sub_x - 1, sub_y + 1) | raw(sub_x + 1, sub_y + 1)) & 0x0c09) out = 2;
        seen = std::uint8_t(out + 1);
        return out;
    };
    const int start_x = std::clamp(int(from_x * 5), 0, width - 1), start_y = std::clamp(int(from_y * 5), 0, height - 1);
    const int end_x = std::clamp(int(goal_x * 5), 0, width - 1), end_y = std::clamp(int(goal_y * 5), 0, height - 1);
    const auto left = [&](int sub_x, int sub_y) {
        const int off_x = std::abs(sub_x - end_x), off_y = std::abs(sub_y - end_y);
        return std::uint32_t(10 * std::max(off_x, off_y) + 4 * std::min(off_x, off_y));
    };
    const auto estimate = [&](int sub_x, int sub_y) { return goals ? 0U : left(sub_x, sub_y); };   // many goals: no one way to hurry to
    struct Node { std::uint32_t total; int sub_x, sub_y; };
    const auto later = [](const Node& one, const Node& other) { return one.total > other.total; };
    std::priority_queue<Node, std::vector<Node>, decltype(later)> queue(later);
    const std::size_t start = index_of(start_x, start_y);
    cost_[start] = 0; stamp_[start] = round_; came_[start] = 8;
    queue.push({ estimate(start_x, start_y), start_x, start_y });
    static constexpr std::array<std::pair<int, int>, 8> kSteps{ { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 }, { 1, 1 }, { -1, 1 }, { 1, -1 }, { -1, -1 } } };
    std::size_t nearest = start;
    std::uint32_t nearest_left = left(start_x, start_y);
    std::optional<std::size_t> end;
    while (!queue.empty()) {
        const auto node = queue.top();
        queue.pop();
        const std::size_t here = index_of(node.sub_x, node.sub_y);
        if (node.total > cost_[here] + estimate(node.sub_x, node.sub_y)) continue;
        if (goals ? (*goals)[here] != 0
                  : (node.sub_x - end_x) * (node.sub_x - end_x) + (node.sub_y - end_y) * (node.sub_y - end_y) <= radius * radius) { end = here; break; }
        if (const auto to_go = left(node.sub_x, node.sub_y); to_go < nearest_left) { nearest_left = to_go; nearest = here; }
        for (std::size_t way = 0; way < kSteps.size(); ++way) {
            const int next_x = node.sub_x + kSteps[way].first, next_y = node.sub_y + kSteps[way].second;
            if (next_x < 0 || next_y < 0 || next_x >= width || next_y >= height) continue;
            const auto footing = kind(next_x, next_y);
            if (footing == 0) continue;
            std::uint32_t step = (way < 4 ? 10U : 14U) + (footing == 1 ? 60U : footing == 2 ? 8U : 0U);
            // Round a corner when it must: the stairs out of some cellars are a slant no wider.
            if (way >= 4 && (kind(node.sub_x, next_y) == 0 || kind(next_x, node.sub_y) == 0)) step += 40;
            for (const auto& [off_x, off_y] : avoid)
                if (std::abs(off_x * 5 - float(next_x)) < 4 && std::abs(off_y * 5 - float(next_y)) < 4) step += 400;
            const std::uint32_t total = cost_[here] + step;
            const std::size_t next = index_of(next_x, next_y);
            if (stamp_[next] == round_ && cost_[next] <= total) continue;
            stamp_[next] = round_;
            cost_[next] = total;
            came_[next] = std::uint8_t(way);
            queue.push({ total + estimate(next_x, next_y), next_x, next_y });
        }
    }
    path.reached = end.has_value();
    std::size_t spot = end.value_or(nearest);
    while (came_[spot] != 8) {
        const int sub_x = int(spot % std::size_t(width)), sub_y = int(spot / std::size_t(width));
        path.points.emplace_back((float(sub_x) + 0.5f) / 5, (float(sub_y) + 0.5f) / 5);
        spot = index_of(sub_x - kSteps[came_[spot]].first, sub_y - kSteps[came_[spot]].second);
    }
    std::ranges::reverse(path.points);
    return path;
}

// On map 1 the Great Marsh's stands at the far end of a dead end: 223 cells there and 108 back, 138 without it. Heroes
// went home for potions three times on that walk, from the act's town each time, and 6 of 48 lost ten minutes and more.
// The next level's does as well. Where that has none, by Andariel, Duriel, Mephisto and the Ancients, it's worth any walk.
bool waypoint_out_of_the_way(World& world, LevelGraph& graph, int target) {
    constexpr float kDetour = 100;              // cells
    const auto& level = *world.level;
    const auto hop = next_hop_to(world, graph, target, false);
    if ((hop.kind != Hop::Kind::edge && hop.kind != Hop::Kind::warp) || !has_waypoint(*world.game_data, hop.level)) return false;
    const Spot here{ float(world.actor->player.x), float(world.actor->player.y) };
    const auto lamp = placed_operate(*world.game_data, level, operate_fn::kWaypoint, here.first, here.second);
    if (!lamp) return false;
    static_cast<void>(world.game_data->level(hop.level));                 // built, and the one after, so that they're next to it
    if (hop.onward > 0) static_cast<void>(world.game_data->level(hop.onward));
    PathFinder finder;
    const auto way_out = [&](const Spot& from) {
        return hop.kind == Hop::Kind::warp ? finder.to_warp(level, from.first, from.second, level.warps[std::size_t(hop.index)])
                                           : finder.to_edge(level, from.first, from.second, hop.level, hop.onward); };
    const auto length = [](const PathFinder::Path& path, Spot from) {
        float cells = 0;
        for (const auto& spot : path.points) { cells += std::hypot(spot.first - from.first, spot.second - from.second); from = spot; }
        return cells;
    };
    const auto there = finder.to_spot(level, here.first, here.second, lamp->first, lamp->second, 1.5f);
    if (!there.reached || there.points.empty()) return false;
    const Spot beside_lamp = there.points.back();
    const auto straight = way_out(here), after = way_out(beside_lamp);
    return straight.reached && after.reached && length(there, here) + length(after, beside_lamp) - length(straight, here) > kDetour;
}

}  // namespace d2d::autopilot
