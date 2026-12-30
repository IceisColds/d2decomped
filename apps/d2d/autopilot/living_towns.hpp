// SPDX-License-Identifier: GPL-3.0-or-later
// Offline party scenery. Only the draw list sees these coordinates.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <optional>
#include <string_view>
#include <vector>

namespace d2d::client::living {

// Not World::Player::walk_pending: it stays set after a plain walk ends.
template<class Hero>
bool busy(const Hero& hero) {
    return hero.player.walking || hero.pmode >= 0 || hero.ghost || hero.out || hero.body
        || hero.away_until || hero.take_portal >= 0 || hero.take_warp >= 0 || hero.interact_npc >= 0
        || hero.pick_item >= 0 || hero.store.npc >= 0 || hero.held;
}

struct Point {
    float x, y;
    bool operator==(const Point&) const = default;
};

inline float distance(Point first, Point last) {
    return std::hypot(first.x - last.x, first.y - last.y);
}

inline Point along(Point start, Point end, float part) {
    return { start.x + (end.x - start.x) * part, start.y + (end.y - start.y) * part };
}

inline float clearance(Point spot, Point start, Point end) {
    const float dx = end.x - start.x, dy = end.y - start.y;
    const float length = dx * dx + dy * dy;
    const float part = length > 0 ? ((spot.x - start.x) * dx + (spot.y - start.y) * dy) / length : 0;
    return distance(spot, along(start, end, std::clamp(part, 0.f, 1.f)));
}

// Local offsets in cells, relative to wherever the leader stopped. Prefer
// a broad circle in camp, two rows at the docks and tighter groups in Act IV.
inline constexpr std::array<Point, 8> kSpots[]{
    {{ {2, 0}, {1.6f, 1.6f}, {0, 2}, {-1.6f, 1.6f}, {-2, 0}, {-1.6f, -1.6f}, {0, -2}, {1.6f, -1.6f} }},
    {{ {-2, 1}, {-2, -1}, {-1, -2}, {1, -2}, {2, -1}, {2, 1}, {1, 2}, {-1, 2} }},
    {{ {-2, -1}, {-1, -1}, {1, -1}, {2, -1}, {2, 1}, {1, 1}, {-1, 1}, {-2, 1} }},
    {{ {0, -1.6f}, {1.2f, -1.2f}, {1.6f, 0}, {1.2f, 1.2f}, {0, 1.6f}, {-1.2f, 1.2f}, {-1.6f, 0}, {-1.2f, -1.2f} }},
    {{ {-2, 0}, {-2, -1.4f}, {0, -2}, {2, -1.4f}, {2, 0}, {2, 1.4f}, {0, 2}, {-2, 1.4f} }}
};

struct Streets {
    std::vector<Point> stops;
    std::vector<Point> occupied;

    bool free(Point spot) const {
        for (std::size_t i = 0; i < stops.size(); ++i) {
            if (distance(spot, stops[i]) < 1.6f) return false;
            for (std::size_t j = 0; j < i; ++j)
                if (clearance(spot, stops[i], stops[j]) < 0.65f) return false;
        }
        return true;
    }
};

template<class Level>
Streets streets(const Level& level) {
    Streets result;
    for (const auto& [across, down] : { level.start, level.portal_spot })
        if (level.inside(across, down)) result.stops.push_back({ across, down });
    for (const auto& warp : level.warps) result.stops.push_back({ warp.unit_x, warp.unit_y });
    for (const auto& npc : level.npcs) {
        if (npc.interact || npc.operate_fn) result.stops.push_back({ npc.x, npc.y });
        else if (npc.root == "monsters") result.occupied.push_back({ npc.x, npc.y });
    }
    // An outdoor exit can be a walkable edge with no warp. One anchor
    // per opening, even before the neighbouring level has loaded.
    const auto edge = [&](int count, Point start, Point step) {
        int first = -1;
        const auto spot_at = [&](float index) { return Point{ start.x + index * step.x, start.y + index * step.y }; };
        for (int i = 0; i <= count; ++i) {
            const auto pos = spot_at(float(i));
            if (i < count && !level.blocked_here(pos.x, pos.y, 0x0c09)) {
                if (first < 0) first = i;
            } else if (first >= 0) {
                result.stops.push_back(spot_at(float(first + i - 1) / 2));
                first = -1;
            }
        }
    };
    const int width = int(level.ds1.width()), height = int(level.ds1.height());
    for (float y : { 0.1f, float(height) - 0.1f }) edge(width * 5, { 0.1f, y }, { 0.2f, 0 });
    for (float x : { 0.1f, float(width) - 0.1f }) edge(height * 5, { x, 0.1f }, { 0, 0.2f });
    return result;
}

inline constexpr int kSettle = 100, kWalk = 30, kFirstTalk = 375, kLine = 70, kGap = 1500;

struct Walk {
    int id = -1;
    Point from{}, to{};
};

template<class Level>
bool reachable(const Level& level, Point from, Point target) {
    // Walks are at most three cells. Check every displayed position
    // and the midpoint between each pair (at most a quarter subtile).
    constexpr int steps = 2 * kWalk;
    for (int i = 0; i <= steps; ++i) {
        const auto pos = along(from, target, float(i) / float(steps));
        if (!level.inside(pos.x - 0.4f, pos.y - 0.4f) || !level.inside(pos.x + 0.4f, pos.y + 0.4f)
            || level.unit_blocked(pos.x, pos.y)) return false;
    }
    return true;
}

inline constexpr std::array<std::string_view, 2> kTalk[]{
    {{ "Your turn on watch.", "Wake me at dusk." }}, {{ "Hear that?", "Just the wind." }},
    {{ "Any luck out there?", "A few coins." }}, {{ "Mind my pack?", "Leave it here." }},
    {{ "How is the arm?", "Still swings." }}, {{ "Save me a seat.", "By the fire." }},
    {{ "Still sharp?", "Sharp enough." }}, {{ "A quiet moment.", "Enjoy it." }}
};

struct Pose {
    Point pos, face;
    bool walking;
    std::string_view text;
};

struct Town {
    bool enabled = false;
    int level = -1, quiet = 0, cooldown = 0, line = -1;
    std::size_t exchange = 0;
    Point leader{};
    std::vector<Walk> walks;

    void cancel() {
        walks.clear();
        quiet = 0;
        line = -1;
    }

    bool advance(int number, Point here, bool busy) {
        if (!enabled) return false;
        if (cooldown > 0) --cooldown;
        if (busy || number != level || here != leader) cancel();
        level = number;
        leader = here;
        if (busy) return false;
        if (quiet < kFirstTalk) ++quiet;
        return quiet >= kSettle;
    }

    // `heroes`: where the others stand. They huddle around the leader, so only the
    // spot walked to has to be clear of them; two walks may cross.
    template<class Level>
    void place(const Level& map, const Streets& lanes, const std::vector<Point>& heroes, std::size_t act, int id, Point from, std::size_t slot) {
        const auto& spots = kSpots[act];
        for (std::size_t i = 0; i < spots.size(); ++i) {
            const auto& offset = spots[(slot + i) % spots.size()];
            const Point target{ leader.x + offset.x, leader.y + offset.y };
            const float length = distance(from, target);
            if (length < 0.2f || length > 3 || clearance(leader, from, target) < 0.6f || !lanes.free(target)) continue;
            if (std::ranges::any_of(lanes.occupied, [&](Point pos) { return clearance(pos, from, target) < 0.65f; })) continue;
            if (std::ranges::any_of(heroes, [&](Point pos) { return distance(pos, target) < 0.65f; })) continue;
            if (std::ranges::any_of(walks, [&](const Walk& walk) { return distance(walk.to, target) < 0.8f; })) continue;
            if (!reachable(map, from, target)) continue;
            walks.push_back({ id, from, target });
            return;
        }
    }

    void converse(bool allowed) {
        if (!allowed || walks.size() < 2) line = -1;
        else if (line >= 0) {
            if (++line >= 2 * kLine) line = -1;
        } else if (quiet >= kFirstTalk && cooldown == 0) {
            ++exchange;
            line = 0;
            cooldown = kGap;
        }
    }

    std::optional<Pose> pose(int id, Point from) const {
        if (!enabled) return {};
        const auto found = std::ranges::find(walks, id, &Walk::id);
        if (found == walks.end() || found->from != from) return {};
        const int elapsed = quiet - kSettle - 3 * int(found - walks.begin());
        if (elapsed <= 0) return {};
        if (elapsed >= kWalk) return Pose{ found->to, leader, false, words(id) };
        return Pose{ along(from, found->to, float(elapsed) / kWalk), found->to, true, {} };
    }

    std::string_view words(int id) const {
        if (line < 0 || walks.size() < 2) return {};
        const auto part = std::size_t(line / kLine);
        if (walks[(exchange + part) % walks.size()].id != id) return {};
        return kTalk[(exchange - 1) % std::size(kTalk)][part];
    }
};

}  // namespace d2d::client::living
