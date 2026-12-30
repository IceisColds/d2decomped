// SPDX-License-Identifier: GPL-3.0-or-later
// Session-only run cards. FarmStats confirms a clear *after* a restart
// may already have replaced the party, the map and the game's hit totals.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <string_view>
#include <utility>

namespace d2d::client::autopilot_ui {

struct Expedition {
    std::string target;
    int difficulty = 0;
    std::int64_t number = 0, end = 0, duration = 0;
    std::string mvp, hitter, survivor;
    std::int64_t damage = 0;
    int hit = 0, lowest = 100;
    bool tied = false;
    int rank = 0;
    std::size_t row = 0;   // Stable LootLog index, including after identification.
};

class Expeditions {
public:
    static constexpr std::size_t capacity = 32;
    [[nodiscard]] const auto& history() const { return history_; }

    void begin(std::string_view target, int difficulty, std::int64_t now, std::int64_t runs) {
        if (target.empty()) { discard(); return; }
        if (target != run_.target || difficulty != run_.difficulty || now < start_) {
            discard();
            start_ = now;
            run_.target = target;
            run_.difficulty = difficulty;
        }
        before_ = runs;
        measuring_ = true;
    }

    // Do not bridge a manual interval when confirming a near miss.
    void pause() {
        if (paused_) return;
        paused_ = true;
        for (auto& [name, hero] : party_) hero.recovery = {};
    }

    void enter() {
        if (measuring_) replaced_ = true;
        else discard();
    }

    [[nodiscard]] bool sampling() const { return measuring_ && !replaced_; }

    void damage(const std::string& name, std::int64_t loss, int direct) {
        if (!sampling() || loss <= 0 || name.empty()) return;
        party_[name].damage += loss;
        if (direct > run_.hit) {
            run_.hit = direct;
            run_.hitter = name;
        }
    }

    void life(const std::string& name, int area, std::int64_t now, std::int64_t value, std::int64_t maximum) {
        if (!sampling() || name.empty()) return;
        auto& state = party_[name].recovery;
        if (area <= 0 || value <= 0 || maximum <= 0) { state = {}; return; }
        if (state.area != area || now - state.last > 40) state = {};
        state.area = area;
        state.last = now;
        if (state.until && now > state.until) state.until = 0;
        if (!state.until && state.above && value <= maximum / 4) {
            state.until = now + 10000;
            state.low = 100;
        }
        state.above = value > maximum / 4;
        if (!state.until) return;
        const double percent = 100.0 * double(value) / double(maximum);
        state.low = std::min(state.low, percent);
        if (percent < 50) return;
        if (state.low < best_) {
            best_ = state.low;
            run_.survivor = name;
            run_.lowest = int(best_);
        }
        state.until = 0;
    }

    // Compare logged drops only. Prefer Vex+ in rune order, then unique,
    // set, other runes, rare and ordinary tracked finds. First wins ties.
    void find(std::size_t row, int quality, std::string_view code) {
        if (!sampling()) return;
        int rank = quality == 7 ? 60 : quality == 5 ? 50 : quality == 6 ? 2 : 1;
        if (code.size() == 3 && code.front() == 'r' && code[1] >= '0' && code[1] <= '3' && code[2] >= '0' && code[2] <= '9') {
            const int rune = 10 * (code[1] - '0') + (code[2] - '0');
            if (rune > 0 && rune <= 33) rank = rune >= 26 ? 70 + rune : 2 + rune;
        }
        if (rank > run_.rank) {
            run_.rank = rank;
            run_.row = row;
        }
    }

    void finish(std::int64_t now, std::int64_t runs) {
        if (!measuring_) return;
        measuring_ = false;
        paused_ = false;
        if (runs > before_) {
            run_.number = runs;
            run_.end = now;
            run_.duration = now - start_;
            for (const auto& [name, hero] : party_) {
                if (hero.damage > run_.damage) {
                    run_.mvp = name;
                    run_.damage = hero.damage;
                    run_.tied = false;
                } else if (hero.damage && hero.damage == run_.damage) run_.tied = true;
            }
            history_.push_front(std::move(run_));
            if (history_.size() > capacity) history_.pop_back();
            discard();
        } else if (replaced_) discard();
    }

private:
    struct Recovery {
        int area = 0;
        std::int64_t until = 0, last = 0;
        bool above = false;
        double low = 100;
    };
    struct Hero { std::int64_t damage = 0; Recovery recovery; };
    void discard() {
        party_.clear();
        run_ = {};
        best_ = 100;
        measuring_ = replaced_ = paused_ = false;
    }

    std::map<std::string, Hero> party_;
    std::deque<Expedition> history_;
    Expedition run_;
    std::int64_t start_ = 0, before_ = 0;
    double best_ = 100;
    bool measuring_ = false, replaced_ = false, paused_ = false;
};

}  // namespace d2d::client::autopilot_ui
