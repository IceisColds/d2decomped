// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "autopilot/battle_calls.hpp"

#include <farm_stats.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace d2d::client::autopilot_ui {

// A single temporary caption. It never displaces a find in the session history.
class Commentary {
public:
    BattleCalls battle;
    void report_battle(std::int64_t now);
    void toggle();
    void new_game();
    void observe(const autopilot::DecisionTrace& trace, std::int64_t now);
    [[nodiscard]] bool hall_ready(std::int64_t now) const;
    void hall(std::string message, std::int64_t now);
    void equipped(std::string_view name, std::int64_t now);
    [[nodiscard]] bool enabled() const { return enabled_; }
    [[nodiscard]] bool urgent() const;
    [[nodiscard]] std::string_view caption(std::int64_t now) const;

private:
    enum class Topic { quiet, hall, battle, quest, town, elites, crowd, boss, recovery, gear, rescue, low, retreat, count };
    std::array<std::int64_t, std::size_t(Topic::count)> ready_{};
    Topic current_ = Topic::quiet, previous_ = Topic::quiet;
    std::int64_t until_ = 0;
    bool enabled_ = false;
    std::string text_, low_;
};

// Recognise both command sequences emitted by gear.cpp's goes_on.
[[nodiscard]] int equip_candidate(const std::vector<d2d::game::Command>& commands);

enum class Highlight { level, run, exit, death, find };

struct Moment {
    std::int64_t millis;
    Highlight kind;
    int difficulty;
    std::string area, detail;
    std::size_t row = 0;    // Stable Loot index. Identification can change the displayed name later.
};

// Lives alongside the leader's session totals. No wall clock, save data or world references.
class Recap {
public:
    static constexpr std::size_t capacity = 128;
    Commentary commentary;

    // A restart during drive_autopilot can replace the level before the counters advance.
    void begin(const autopilot::FarmTotals& totals, std::string_view area, int difficulty, int level);

    void find(std::size_t row, std::string_view area);

    void finish(const autopilot::FarmTotals& totals, int level, std::string_view target);

    void toggle_mark(const autopilot::FarmTotals& totals);

    [[nodiscard]] bool marked() const { return mark_.has_value(); }
    [[nodiscard]] const autopilot::FarmTotals& baseline() const;
    [[nodiscard]] const auto& events() const { return events_; }
    [[nodiscard]] std::size_t visible() const { return marked() ? since_ : events_.size(); }
    [[nodiscard]] bool truncated() const { return marked() ? trimmed_mark_ : trimmed_; }

private:
    void add(std::int64_t when, Highlight kind, std::string detail, std::size_t row = 0, std::string_view place = {});

    std::deque<Moment> events_;
    std::optional<autopilot::FarmTotals> mark_;
    std::int64_t millis_ = 0, runs_ = 0, deaths_ = 0, exits_ = 0;
    std::string area_;
    int difficulty_ = 0, level_ = 0;
    std::size_t since_ = 0;
    bool trimmed_ = false, trimmed_mark_ = false;
};

}  // namespace d2d::client::autopilot_ui
