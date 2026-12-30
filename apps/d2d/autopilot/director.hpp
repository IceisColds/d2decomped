// SPDX-License-Identifier: GPL-3.0-or-later
// A bounded offset from the normal camera. No actor or World pointers.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace d2d::client {

class Director {
public:
    struct Offset { float x = 0, y = 0; };
    enum class Shot { lead, action, find, boss, danger, rescue };

    bool enabled = false;
    void reset() {
        const bool keep = enabled;
        *this = {};
        enabled = keep;
    }

    // Gather a single tick's choices before deciding. Equal priorities
    // keep the current subject, then use the party's stable roster order.
    void begin(int level) {
        if (level != level_) reset();
        level_ = level;
        previous_ = offset_;
        best_ = {};
        current_ = {};
        if (hold_) --hold_;
        if (rest_) --rest_;
        if (find_) --find_;
    }

    void hero(int id, Offset delta, bool hurt, bool surrounded, bool raising, bool found) {
        if (found) { finder_ = id; find_ = 75; }
        Shot shot = Shot::lead;
        if (raising) shot = Shot::rescue;
        else if (hurt) shot = Shot::danger;
        else if (find_ && finder_ == id) shot = Shot::find;
        else if (surrounded) shot = Shot::action;
        consider({ shot, id, delta });
    }

    void boss(Offset delta) { consider({ Shot::boss, -1, delta }); }

    void finish() {
        if (!enabled) { reset(); return; }
        if (!hold_ || current_.shot == Shot::lead) {
            if (active_.shot != Shot::lead) rest_ = 75;
            active_ = {};
        } else active_ = current_;
        if (best_.shot > active_.shot && (!rest_ || (best_.shot >= Shot::danger && best_.shot > last_))) {
            active_ = best_;
            last_ = active_.shot;
            hold_ = 75;
            rest_ = 0;
        }
        // A midpoint for bosses, a little more weight on a party member.
        // Maximum displacement is about 136 horizontal or 68 vertical pixels.
        const float weight = active_.shot == Shot::boss ? 0.5f : 0.65f;
        const float scale = std::min(weight, 1.2f / std::max(0.01f, std::hypot(active_.delta.x, active_.delta.y)));
        offset_.x += (active_.delta.x * scale - offset_.x) * 0.14f;
        offset_.y += (active_.delta.y * scale - offset_.y) * 0.14f;
    }

    [[nodiscard]] Offset frame(float blend) const {
        if (!enabled) return {};
        return { std::lerp(previous_.x, offset_.x, blend), std::lerp(previous_.y, offset_.y, blend) };
    }
    [[nodiscard]] Shot shot() const { return active_.shot; }

private:
    struct Subject {
        Shot shot = Shot::lead;
        int id = -1;
        Offset delta;
    };
    void consider(Subject next) {
        if (next.shot == Shot::lead || std::hypot(next.delta.x, next.delta.y) > 6.f) return;
        const bool same = next.id == active_.id && next.shot == active_.shot;
        if (same) current_ = next;
        if (next.shot > best_.shot || (same && next.shot == best_.shot)) best_ = next;
    }
    Subject active_, best_, current_;
    Shot last_ = Shot::lead;
    Offset previous_, offset_;
    int level_ = -1, hold_ = 0, rest_ = 0, finder_ = -1, find_ = 0;
};

}  // namespace d2d::client
