// SPDX-License-Identifier: GPL-3.0-or-later
#include "walker.hpp"

#include <level.hpp>
#include <spawning.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>

namespace d2d::autopilot {

namespace {

using d2d::game::Command;
using d2d::game::World;
namespace cmd = d2d::game::cmd;

constexpr int kMoveTicks = 20;          // a Move is sent again after this many ticks at most
constexpr int kNoHeadwayTicks = 60;     // ticks on one spot before another path is tried
constexpr int kHeldTicks = 20;          // and before a step aside, each given kAsideTicks
constexpr int kAsideTicks = 10;
constexpr float kJumpReach = 7;         // cells a Teleport goes at most: the rooms round the player, and the screen
constexpr float kJumpClear = 4;         // and no monster this near where it lands
constexpr std::size_t kJumpPoints = 200, kJumpLeast = 18;       // subtiles of path it saves, at most and at least
constexpr int kJumpTicks = 15;          // between two
constexpr int kJumpManaLeft = 40;       // percent of the mana kept
constexpr float kDashClear = 6, kDashTight = 3.5f;              // a dash's landings: clear of everyone if it can, and when it's beset
constexpr float kDashBeset = 5;         // a monster this near
constexpr float kSoulSight = 12;        // and a soul's lightning, from as far as it's seen
constexpr int kHopsNowhere = 8, kStandUpTicks = 400;  // hops within kHopsRound cells, then so long without
constexpr float kHopsRound = 14.f;
constexpr int kDashTicks = 4, kDashManaLeft = 15, kHemmedTicks = 12;
constexpr int kReplans = 4;             // other paths tried before giving up

float off_player(const World& world, float spot_x, float spot_y) {
    const auto& player = world.actor->player;
    return std::hypot(spot_x - float(player.x), spot_y - float(player.y));
}

// In any warp's click box: a fresh Move there goes through it.
bool on_any_warp(const World& world, float spot_x, float spot_y) {
    return std::ranges::any_of(world.level->warps, [&](const d2d::game::LevelWarp& warp) { return World::warp_clicked(warp, spot_x, spot_y); });
}

// Subtiles between a spot and an object's footprint.
int gap_to(const d2d::game::Npc& object, float spot_x, float spot_y) {
    const auto gap = [](int from, int centre, int size) {
        const int low = centre - size / 2;
        return std::max({ low - from, from - (low + std::max(size, 1) - 1), 0 });
    };
    return std::max(gap(int(spot_x * 5), int(object.x * 5), object.size_x), gap(int(spot_y * 5), int(object.y * 5), object.size_y));
}

}  // namespace

int teleport_here(const World& world) {
    if (world.level->teleport != 1 || d2d::game::in_town(world.level)) return -1;
    const auto& skills = world.game_data->skills;
    const auto found = skills.by_name.find("Teleport");
    if (found == skills.by_name.end()) return -1;
    const auto& character = world.actor->character;
    const auto& ids = skills.class_ids[std::size_t(std::clamp(character.character_class, 0, 6))];
    const auto slot = std::ranges::find(ids, found->second);
    return slot != ids.end() && character.stats.skills[std::size_t(slot - ids.begin())] > 0 ? found->second : -1;
}

void Walker::reset() {
    path_ = {};
    level_ = nullptr;
    neighbour_ = warp_ = -1;
    finder_.avoid.clear();
    next_ = best_ = 0;
    since_sent_ = no_headway_ = replans_ = door_wait_ = door_asks_ = warp_tries_ = edge_tries_ = 0;
    sent_x_ = sent_y_ = held_x_ = held_y_ = -1;
}

float Walker::left() const {
    float length = 0;
    for (std::size_t step = next_ + 1; step < path_.points.size(); ++step)
        length += std::hypot(path_.points[step].first - path_.points[step - 1].first, path_.points[step].second - path_.points[step - 1].second);
    return length;
}

Walker::State Walker::to(World& world, std::vector<Command>& commands, float goal_x, float goal_y, float radius) {
    const auto& player = world.actor->player;
    const bool same = level_ == world.level && neighbour_ < 0 && warp_ < 0 && radius == radius_ && std::hypot(goal_x - goal_x_, goal_y - goal_y_) < 1.f;
    if (!same) {
        reset();
        level_ = world.level;
        goal_x_ = goal_x; goal_y_ = goal_y; radius_ = radius;
        path_ = finder_.to_spot(*level_, float(player.x), float(player.y), goal_x, goal_y, radius);
    }
    if (off_player(world, goal_x, goal_y) <= radius + 0.2f) return State::arrived;
    const auto state = follow(world, commands, -1);
    // There at once as it was planned, and pushed off since. Less than a cell is let be, as a goal's move is above: walked
    // after at every step, one who wanders kept a hero from his level and a party from its errand.
    if (state != State::arrived || !path_.reached || !path_.points.empty() || off_player(world, goal_x, goal_y) <= radius + 1.2f) return state;
    path_ = finder_.to_spot(*level_, float(player.x), float(player.y), goal_x, goal_y, radius);
    next_ = best_ = 0;
    no_headway_ = 0;
    sent_x_ = -1;
    return follow(world, commands, -1);
}

Walker::State Walker::over(World& world, std::vector<Command>& commands, int neighbour, int onward) {
    const auto& player = world.actor->player;
    if (level_ != world.level || neighbour_ != neighbour) {
        reset();
        level_ = world.level;
        neighbour_ = neighbour;
        onward_ = onward;
        static_cast<void>(world.game_data->level(neighbour));            // built, so that it's next to this one,
        if (onward > 0) static_cast<void>(world.game_data->level(onward));   // and that one next to it
        path_ = finder_.to_edge(*level_, float(player.x), float(player.y), neighbour, onward);
    }
    const auto state = path_.points.empty() ? State::stuck : follow(world, commands, -1);
    if (state != State::arrived) return state;
    // At the edge and still on this level: straight over it, a few times.
    if (edge_tries_ > 5 * kMoveTicks) return State::stuck;
    if (world.actor->pmode < 0 && edge_tries_++ % kMoveTicks == 0) commands.emplace_back(cmd::Move{ path_.points.back().first, path_.points.back().second, true });
    return State::walking;
}

Walker::State Walker::through(World& world, std::vector<Command>& commands, int index) {
    if (index < 0 || std::size_t(index) >= world.level->warps.size()) return State::stuck;
    const auto& warp = world.level->warps[std::size_t(index)];
    const auto& player = world.actor->player;
    if (level_ != world.level || warp_ != index) {
        reset();
        level_ = world.level;
        warp_ = index;
        path_ = finder_.to_warp(*level_, float(player.x), float(player.y), warp);
    }
    // Right up to it: the game's own walk only goes straight at a warp.
    if (!World::warp_close(warp, float(player.x), float(player.y)) && warp_tries_ == 0) {
        const auto state = follow(world, commands, index);
        if (state != State::arrived) return state;
        if (!path_.reached && off_player(world, warp.unit_x, warp.unit_y) > 6.f) return State::stuck;
    }
    if (world.actor->pmode >= 0 || warp_tries_++ % kMoveTicks != 0) return State::walking;
    if (warp_tries_ > 12 * kMoveTicks) return State::stuck;
    if (World::warp_has_click_box(warp)) {
        const auto [spot_x, spot_y] = World::warp_click_spot(warp);
        commands.emplace_back(cmd::Move{ spot_x, spot_y, true });
        return State::walking;
    }
    // LvlWarp's 0 x 0 boxes: the object standing by the warp is the way in.
    int nearest = -1;
    float nearest_off = 4.f;
    for (std::size_t npc = 0; npc < world.level->npcs.size(); ++npc) {
        const auto& object = world.level->npcs[npc];
        if (object.root != "objects" || object.operate_fn == 0) continue;
        if (const float off = std::hypot(object.x - warp.unit_x, object.y - warp.unit_y); off < nearest_off) { nearest_off = off; nearest = int(npc); }
    }
    if (nearest >= 0) commands.emplace_back(cmd::Interact{ nearest });
    else commands.emplace_back(cmd::Move{ warp.unit_x, warp.unit_y, true });
    return State::walking;
}

bool Walker::open_door(World& world, std::vector<Command>& commands) {
    // A shut door over the next cells of the path.
    const std::size_t last = std::min(next_ + 14, path_.points.size());
    for (std::size_t step = next_; step < last; ++step) {
        const int door = shut_door(*world.level, path_.points[step].first, path_.points[step].second);
        if (door < 0) continue;
        // The game goes straight at a door, and opens it from two subtiles off (rules::object_reach):
        // up to it along the path first, and a step nearer when it didn't hear.
        if (gap_to(world.level->npcs[std::size_t(door)], float(world.actor->player.x), float(world.actor->player.y)) > (door_asks_ > 2 ? 1 : 2)) break;
        if (door_wait_ > 0) { --door_wait_; return true; }
        ++door_asks_;
        door_wait_ = 25;
        commands.emplace_back(cmd::Interact{ door });
        return true;
    }
    door_wait_ = 0;
    if (no_headway_ == 0) door_asks_ = 0;
    return false;
}

// Hemmed in by townsfolk or a hireling, whom the path doesn't know of and the
// game's walk won't push through: a step to each side in turn, till one goes.
bool Walker::step_aside(World& world, std::vector<Command>& commands) {
    if (no_headway_ < kHeldTicks) { held_x_ = held_y_ = -1; return false; }
    const auto& player = world.actor->player;
    if (held_x_ < 0) { held_x_ = float(player.x); held_y_ = float(player.y); }
    if (off_player(world, held_x_, held_y_) > 0.7f) {           // out: on from here
        no_headway_ = kNoHeadwayTicks + 1;
        return false;
    }
    if ((no_headway_ - kHeldTicks) % kAsideTicks != 0) return true;
    static constexpr std::array<std::pair<float, float>, 8> kAside{ { { 1.4f, 0.f }, { 0.f, 1.4f }, { -1.4f, 0.f }, { 0.f, -1.4f }, { 1.f, 1.f }, { -1.f, 1.f }, { -1.f, -1.f }, { 1.f, -1.f } } };
    const auto turn = std::size_t(replans_ * 4 + (no_headway_ - kHeldTicks) / kAsideTicks);
    const auto& [aside_x, aside_y] = kAside[turn % kAside.size()];
    const float to_x = float(player.x) + aside_x, to_y = float(player.y) + aside_y;
    // Not off the level: a Barbarian who had shouted twice at Kurast's gate stepped back into town, 250 times over.
    const bool on_level = to_x >= 0 && to_y >= 0 && to_x < float(world.level->ds1.width()) && to_y < float(world.level->ds1.height());
    if (on_level && clear_line(*world.level, float(player.x), float(player.y), to_x, to_y, kWalkMask))
        commands.emplace_back(cmd::Move{ to_x, to_y, !on_any_warp(world, to_x, to_y) });
    sent_x_ = -1;
    return true;
}

bool Walker::can_jump(const World& world, bool dash) const {
    const int skill = teleport_here(world);
    if (skill < 0) return false;
    const auto& character = world.actor->character;
    const int level = d2d::game::skill_level(*world.game_data, character, skill, {});
    const std::int64_t left = character.stats.get(d2d::d2s::kMana) - d2d::rules::mana_cost(world.game_data->skills.rows[std::size_t(skill)], level);
    return left * 100 >= character.stats.get(d2d::d2s::kMaxMana) * (dash ? kDashManaLeft : kJumpManaLeft);
}

// Whether a Teleport to the spot lands there: free, and in one of the rooms round the hero (FUN_00463740). The void beside the
// Arcane Sanctuary's walks is neither blocked nor in a room: a Sorceress cast at it again and again where she stood.
static bool lands(const World& world, const Spot& spot) {
    const auto& level = *world.level;
    const auto& player = world.actor->player;
    if (spot.first < 0 || spot.second < 0 || spot.first >= float(level.ds1.width()) || spot.second >= float(level.ds1.height())
        || level.unit_blocked(spot.first, spot.second, player.shape)) return false;
    const int sub_x = level.world_x * 5 + int(std::floor(spot.first * 5)), sub_y = level.world_y * 5 + int(std::floor(spot.second * 5));
    return std::ranges::any_of(d2d::game::missile_rooms(*world.game_data, level, player.x, player.y, &world.fight.spawning), [&](const std::array<int, 4>& rect) {
        return sub_x >= rect[0] && sub_y >= rect[1] && sub_x < rect[0] + rect[2] && sub_y < rect[1] + rect[3]; });
}

// On past a pack and off again, back where she came from: a Sorceress hopped 8,700 times over the same eight cells of the
// Arcane Sanctuary, 103 minutes of 150, her life full.
// Only a hop along her way takes her on: beset by the Summoner's place she was off 96 cells across the level to be clear.
void Walker::count_hop(const World& world, bool onward) {
    const auto& player = world.actor->player;
    if (hops_on_ != world.level || (onward && std::hypot(player.x - hops_x_, player.y - hops_y_) > kHopsRound)) {
        hops_on_ = world.level;
        hops_x_ = float(player.x); hops_y_ = float(player.y);
        hops_ = 0;
    }
    if (++hops_ < kHopsNowhere) return;
    hops_ = 0;
    standing_up_ = kStandUpTicks;
}

// Teleport to the furthest spot of the path within reach that no monsters stand round, while there's mana for a
// fight left: past packs, doors and the way round a wall. Not away from a hero who's down. A dash is Alex's way
// to the Viper Amulet: one hop after another, each to where the vipers' charge (12 subtiles, FUN_005f1b60) won't reach
// and, if there's such a spot, round a corner from every soul.
bool Walker::jump(World& world, std::vector<Command>& commands) {
    if (jump_wait_ > 0) { --jump_wait_; return false; }
    const auto& hero = *world.actor;
    const int skill = jumps_ && !hero.ghost ? teleport_here(world) : -1;
    if (skill < 0 || std::ranges::any_of(world.players, [](const auto& member) { return member->ghost || member->body; })) return false;
    if (!can_jump(world, dash_)) return false;
    const auto crowded = [&](const Spot& spot, float clear) {
        return std::ranges::any_of(world.fight.monsters, [&](const auto& monster) {
            return monster.alive() && monster.align == 0 && std::hypot(monster.unit.x - spot.first, monster.unit.y - spot.second) < clear; });
    };
    const auto& kinds = world.game_data->monsters.types;
    const auto seen = [&](const Spot& spot) {
        return std::ranges::any_of(world.fight.monsters, [&](const auto& monster) {
            return monster.alive() && monster.align == 0 && kinds[std::size_t(monster.type)].ai_name == "WillOWisp" && std::hypot(monster.unit.x - spot.first, monster.unit.y - spot.second) < kSoulSight
                && clear_line(*world.level, float(monster.unit.x), float(monster.unit.y), spot.first, spot.second, kMissileMask); });
    };
    struct Landing { float clear = kJumpClear; bool hidden = false; };
    std::vector<Landing> landings;
    if (dash_) landings = { { kDashClear, true }, { kJumpClear, true }, { kDashClear, false } };
    landings.push_back({});
    const bool beset = dash_ && crowded({ float(hero.player.x), float(hero.player.y) }, kDashBeset);
    if (beset) landings.push_back({ kDashTight, false });
    const std::size_t last = std::min(next_ + kJumpPoints, path_.points.size() - 1);
    const auto hop = [&](const Spot& spot) {
        jump_wait_ = dash_ ? kDashTicks : kJumpTicks;
        sent_x_ = -1;
        hemmed_ = 0;
        if (dash_) count_hop(world, true);
        commands.emplace_back(cmd::UseSkill{ skill, spot.first, spot.second, -1, false });
        return true;
    };
    for (const auto& landing : landings)
        for (std::size_t step = last; step >= next_ + kJumpLeast; --step) {
            const auto& spot = path_.points[step];
            if (off_player(world, spot.first, spot.second) > kJumpReach || on_any_warp(world, spot.first, spot.second) || crowded(spot, landing.clear) || (landing.hidden && seen(spot)) || !lands(world, spot)) continue;
            return hop(spot);
        }
    if (!beset || last < next_ + kJumpLeast) return false;             // at its end the altar's in reach
    // The way ahead's full of them: any clear spot, the nearest to that way's end.
    const Spot* const end = &path_.points[last];
    std::optional<Spot> aside;
    float least = std::numeric_limits<float>::max();
    for (int turn = 0; turn < 16; ++turn)
        for (const float reach : { kJumpReach - 0.5f, kJumpReach * 0.6f }) {
            const float angle = float(turn) * std::numbers::pi_v<float> / 8;
            const Spot spot{ float(hero.player.x) + std::cos(angle) * reach, float(hero.player.y) + std::sin(angle) * reach };
            const float off = std::hypot(spot.first - end->first, spot.second - end->second);
            if (off >= least || !lands(world, spot) || on_any_warp(world, spot.first, spot.second) || crowded(spot, kJumpClear)) continue;
            least = off;
            aside = spot;
        }
    if (aside) return hop(*aside);
    hemmed_ = kHemmedTicks;
    return false;
}

// Alex's Sorceress stood in the Arcane Sanctuary with a dozen round her, opening a portal home or a few steps from
// where she was walking to, too few for a jump: 82 of 107 exits there came on one map.
bool Walker::hop_off(World& world, std::vector<Command>& commands) {
    if (jump_wait_ > 0) { --jump_wait_; return true; }
    const auto& hero = *world.actor;
    if (hero.ghost || hero.pmode >= 0 || !can_jump(world, true)) return false;
    const auto room = [&](const Spot& spot) {
        float least = std::numeric_limits<float>::max();
        for (const auto& monster : world.fight.monsters)
            if (monster.alive() && monster.align == 0) least = std::min(least, float(std::hypot(monster.unit.x - spot.first, monster.unit.y - spot.second)));
        return least;
    };
    const float here = room({ float(hero.player.x), float(hero.player.y) });
    if (here >= kDashTight) return false;
    std::optional<Spot> best;
    // Any place with more room than this: in Hell's packs none was four cells clear, and she stood and fought where she was,
    // in 32 of 60 exits from the Sanctuary till her life was gone.
    constexpr float kRoomier = 1;
    float most = here + kRoomier;
    for (int turn = 0; turn < 16; ++turn)
        for (const float reach : { kJumpReach - 0.5f, kJumpReach * 0.8f, kJumpReach * 0.6f, kJumpReach * 0.4f }) {
            const float angle = float(turn) * std::numbers::pi_v<float> / 8;
            const Spot spot{ float(hero.player.x) + std::cos(angle) * reach, float(hero.player.y) + std::sin(angle) * reach };
            if (!lands(world, spot) || on_any_warp(world, spot.first, spot.second)) continue;
            if (const float clear = room(spot); clear > most) { most = clear; best = spot; }
        }
    if (!best) {
        // Then she fights: where the Summoner should be she waited for him among them, neither hopping nor fighting.
        hemmed_ = kHemmedTicks;
        return false;
    }
    jump_wait_ = kDashTicks;
    hemmed_ = 0;
    sent_x_ = -1;
    count_hop(world, false);
    commands.emplace_back(cmd::UseSkill{ teleport_here(world), best->first, best->second, -1, false });
    return true;
}

Walker::State Walker::follow(World& world, std::vector<Command>& commands, int keep_off_warps_but) {
    const auto& player = world.actor->player;
    if (path_.points.empty()) return State::arrived;
    // Where on the path the player is: its nearest point from the last one on.
    float nearest = std::numeric_limits<float>::max();
    for (std::size_t step = next_; step < std::min(next_ + 60, path_.points.size()); ++step)
        if (const float off = off_player(world, path_.points[step].first, path_.points[step].second); off < nearest) { nearest = off; next_ = step; }
    if (next_ + 1 >= path_.points.size() && nearest < 0.5f) return State::arrived;
    if (next_ > best_) { best_ = next_; no_headway_ = 0; }
    else if (world.actor->pmode < 0 || world.actor->ghost) ++no_headway_;            // casting, he isn't held up
    if (nearest > 3.f || no_headway_ > kNoHeadwayTicks) {
        if (no_headway_ > kNoHeadwayTicks) {
            if (++replans_ > kReplans) return State::stuck;
            const auto [ahead_x, ahead_y] = path_.points[std::min(next_ + 3, path_.points.size() - 1)];
            finder_.avoid.emplace_back(ahead_x, ahead_y);
        }
        path_ = warp_ >= 0 ? finder_.to_warp(*level_, float(player.x), float(player.y), level_->warps[std::size_t(warp_)])
              : neighbour_ >= 0 ? finder_.to_edge(*level_, float(player.x), float(player.y), neighbour_, onward_)
                                : finder_.to_spot(*level_, float(player.x), float(player.y), goal_x_, goal_y_, radius_);
        next_ = best_ = 0;
        no_headway_ = 0;
        sent_x_ = -1;
        if (path_.points.empty()) return neighbour_ >= 0 ? State::stuck : State::arrived;
    }
    ++since_sent_;
    if (world.actor->pmode >= 0 && !world.actor->ghost) return State::walking;       // a ghost walks in its dead mode
    if (jump(world, commands)) return State::walking;
    if (open_door(world, commands) || step_aside(world, commands)) return State::walking;
    // Straight on as far as no wall's in the way, off the warps' click boxes.
    std::size_t ahead = std::min(next_ + 36, path_.points.size() - 1);
    const auto on_warp = [&](const Spot& spot) {
        for (std::size_t warp = 0; warp < world.level->warps.size(); ++warp)
            if (int(warp) != keep_off_warps_but && World::warp_clicked(world.level->warps[warp], spot.first, spot.second)) return true;
        return false;
    };
    while (ahead > next_ + 1 && (on_warp(path_.points[ahead])
                                 || !clear_line(*world.level, float(player.x), float(player.y), path_.points[ahead].first, path_.points[ahead].second, kWalkMask)))
        ahead -= ahead > next_ + 8 ? 4 : 1;
    const auto [spot_x, spot_y] = path_.points[ahead];
    const bool near_sent = sent_x_ >= 0 && off_player(world, sent_x_, sent_y_) < 2.5f;
    if (!player.walking || near_sent || since_sent_ >= kMoveTicks || sent_x_ < 0) {
        // The next point itself can be in a warp's click box (the player stands on a warp it just came
        // through): a held button's walk there, which takes no warp (World::apply's walk_to).
        commands.emplace_back(cmd::Move{ spot_x, spot_y, !on_warp(path_.points[ahead]) });
        sent_x_ = spot_x; sent_y_ = spot_y;
        since_sent_ = 0;
    }
    return State::walking;
}

}  // namespace d2d::autopilot
