// SPDX-License-Identifier: GPL-3.0-or-later
// Offline commentary, in active autopilot milliseconds. All evidence is
// discarded on leaving the area. No stored World, hero or drop references.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace d2d::client::autopilot_ui {

class BattleCalls {
public:
    void begin(int area, std::int64_t now) {
        if (area != area_ || now < now_ || now - now_ > 200) {
            heroes_ = {};
            pending_ = {};
            area_ = area;
        }
        now_ = now;
        if (now >= pending_.until) pending_ = {};
    }

    void kill(int id, std::string_view name) {
        if (auto* hero = track(id); hero && !name.empty()) {
            hero->kills[hero->next] = now_;
            hero->next = (hero->next + 1) % hero->kills.size();
            const auto oldest = hero->kills[hero->next];
            if (oldest >= 0 && now_ - oldest <= 5000 && available(Kind::streak))
                offer(Kind::streak, std::format("{}: 5 kills in 5s", name));
        }
    }

    // Only HitSource::player reaches this point. Loss is actual enemy life
    // removed in 256ths, excluding excess damage, pets and ongoing effects.
    void hit(std::string_view name, int loss) {
        if (area_ <= 0 || loss < 1000 * 256 || name.empty() || loss <= pending_.damage || !available(Kind::hit)) return;
        offer(Kind::hit, std::format("{} hits for {}", name, loss / 256), loss);
    }

    void life(int id, std::string_view name, std::int64_t value, std::int64_t maximum) {
        auto* hero = track(id);
        if (!hero) return;
        if (value <= 0 || maximum <= 0 || name.empty()) {
            *hero = {};
            if (pending_.owner == id) pending_ = {};
            return;
        }
        const int percent = int(std::clamp(double(value) * 100 / double(maximum), 0., 100.));
        if (hero->until && now_ > hero->until) hero->until = 0;
        if (value <= maximum / 10 && hero->healthy && !hero->until) {
            hero->until = now_ + 10000;
            hero->lowest = percent;
        }
        hero->healthy = value > maximum / 10;
        if (!hero->until) return;
        hero->lowest = std::min(hero->lowest, percent);
        if (percent >= 50) {
            if (available(Kind::escape)) {
                offer(Kind::escape, std::format("{} back from {}% life", name,
                      hero->lowest ? std::to_string(hero->lowest) : std::string("<1")));
                pending_.owner = id;
            }
            hero->until = 0;
        }
    }

    void rune(std::string_view name, std::string_view item) {
        if (area_ <= 0 || name.empty() || !available(Kind::rune)) return;
        item = item.substr(0, item.find_first_of("\r\n"));
        offer(Kind::rune, std::format("{} found {}", name, item.empty() ? "a high rune" : item));
    }

    [[nodiscard]] std::string take(bool clear) {
        if (!clear || area_ <= 0 || pending_.kind == Kind::none || now_ < ready_) return {};
        ready_ = now_ + 15000;
        repeat_[std::size_t(pending_.kind)] = now_ + 45000;
        std::string text;
        text.swap(pending_.text);
        pending_ = {};
        return text;
    }

private:
    enum class Kind { none, hit, streak, escape, rune };
    struct Hero {
        int id = -1;
        std::array<std::int64_t, 5> kills{ -1, -1, -1, -1, -1 };
        std::size_t next = 0;
        bool healthy = false;
        std::int64_t until = 0;
        int lowest = 100;
    };
    struct Line {
        Kind kind = Kind::none;
        std::int64_t until = 0;
        int damage = 0, owner = -1;
        std::string text;
    };
    Hero* track(int id) {
        if (area_ <= 0 || id < 0) return nullptr;
        for (auto& hero : heroes_) if (hero.id == id) return &hero;
        for (auto& hero : heroes_) if (hero.id < 0) { hero.id = id; return &hero; }
        return nullptr;
    }
    bool available(Kind kind) const {
        return now_ >= repeat_[std::size_t(kind)] && (kind > pending_.kind || (kind == Kind::hit && pending_.kind == kind));
    }
    void offer(Kind kind, std::string text, int damage = 0) {
        pending_ = { kind, now_ + (kind == Kind::rune ? 10000 : 4000), damage, -1, std::move(text) };
    }

    std::array<Hero, 8> heroes_{};
    std::array<std::int64_t, 5> repeat_{};
    Line pending_;
    int area_ = 0;
    std::int64_t now_ = 0, ready_ = 0;
};

}  // namespace d2d::client::autopilot_ui
