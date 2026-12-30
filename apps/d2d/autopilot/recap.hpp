// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <farm_stats.hpp>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>

namespace d2d::client::autopilot_ui {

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
