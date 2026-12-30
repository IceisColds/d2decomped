// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/recap.hpp"

#include <utility>

namespace d2d::client::autopilot_ui {

void Recap::begin(const autopilot::FarmTotals& totals, std::string_view area, int difficulty, int level) {
    millis_ = totals.active_ms;
    runs_ = totals.runs;
    deaths_ = totals.deaths;
    exits_ = totals.chickens;
    if (area != area_) area_ = area;
    difficulty_ = difficulty;
    level_ = level;
}

void Recap::find(std::size_t row, std::string_view area) {
    add(millis_, Highlight::find, {}, row, area);
}

void Recap::finish(const autopilot::FarmTotals& totals, int level, std::string_view target) {
    const auto when = totals.active_ms;
    if (level > level_) add(when, Highlight::level, "Level " + std::to_string(level));
    if (totals.runs > runs_) add(when, Highlight::run, std::string(target));
    if (totals.deaths > deaths_) add(when, Highlight::death, "Death");
    if (totals.chickens > exits_) add(when, Highlight::exit, "Emergency exit");
}

void Recap::toggle_mark(const autopilot::FarmTotals& totals) {
    if (mark_) mark_.reset();
    else mark_ = totals;
    since_ = 0;
    trimmed_mark_ = false;
}

const autopilot::FarmTotals& Recap::baseline() const {
    static constexpr autopilot::FarmTotals empty{};
    return mark_ ? *mark_ : empty;
}

void Recap::add(std::int64_t when, Highlight kind, std::string detail, std::size_t row, std::string_view place) {
    if (events_.size() == capacity) {
        events_.pop_back();
        trimmed_ = true;
    }
    events_.push_front({ when, kind, difficulty_, place.empty() ? area_ : std::string(place), std::move(detail), row });
    if (marked()) {
        if (since_ < capacity) ++since_;
        else trimmed_mark_ = true;
    }
}

}  // namespace d2d::client::autopilot_ui
