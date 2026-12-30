// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/recap.hpp"

#include <format>
#include <utility>
#include <variant>

namespace d2d::client::autopilot_ui {

int equip_candidate(const std::vector<d2d::game::Command>& commands) {
    namespace cmd = d2d::game::cmd;
    int cursor = -1;
    for (const auto& command : commands) {
        if (const auto* bag = std::get_if<cmd::EquipFromBag>(&command)) return bag->item;
        if (cursor >= 0 && std::holds_alternative<cmd::ToBody>(command)) return cursor;
        const auto* pickup = std::get_if<cmd::ToCursor>(&command);
        cursor = pickup ? pickup->item : -1;
    }
    return -1;
}

void Commentary::toggle() {
    enabled_ = !enabled_;
    new_game();
}

void Commentary::report_battle(std::int64_t now) {
    if (!enabled_) return;
    auto words = battle.take(now >= until_);
    if (words.empty()) return;
    current_ = Topic::battle;
    text_ = std::move(words);
    until_ = now + 4000;
}

void Commentary::new_game() {
    battle = {};
    current_ = previous_ = Topic::quiet;
    ready_.fill(0);
    until_ = 0;
    text_.clear();
    low_.clear();
}

bool Commentary::urgent() const { return current_ >= Topic::rescue; }

std::string_view Commentary::caption(std::int64_t now) const {
    if (!enabled_ || now >= until_) return {};
    return text_;
}

bool Commentary::hall_ready(std::int64_t now) const {
    return enabled_ && now >= until_ && now >= ready_[std::size_t(Topic::hall)];
}

void Commentary::hall(std::string message, std::int64_t now) {
    if (message.empty() || !hall_ready(now)) return;
    current_ = Topic::hall;
    text_ = std::move(message);
    until_ = now + 6000;
    ready_[std::size_t(Topic::hall)] = now + 15000;
}

void Commentary::equipped(std::string_view name, std::int64_t now) {
    const auto start = name.find_first_not_of(" \t\r\n");
    if (!enabled_ || start == name.npos || (urgent() && now < until_)) return;
    name.remove_prefix(start);
    current_ = Topic::gear;
    text_ = std::format("Equipped {}", name.substr(0, name.find_first_of("\r\n")));
    until_ = now + 6000;
}

// Read the existing Inspector trace, including its danger thresholds. Unknown labels
// stay silent. Only a transition can speak, even after the caption has expired.
void Commentary::observe(const autopilot::DecisionTrace& trace, std::int64_t now) {
    if (!enabled_) return;
    if (trace.state == "Recovering" || trace.state == "Emergency exit" || trace.state == "New Game") {
        new_game();
        return;
    }
    const autopilot::DecisionReason* life = nullptr;
    const autopilot::DecisionReason* crowd = nullptr;
    const autopilot::DecisionReason* elites = nullptr;
    bool empty = false;
    for (const auto& reason : trace.reasons) {
        if (reason.label == "Life" || reason.label == "Life below threshold") life = &reason;
        else if (reason.label == "Nearby monsters") crowd = &reason;
        else if (reason.label == "Nearby elites") elites = &reason;
        else if (reason.label == "Healing potions") empty = reason.value == "0";
    }
    const auto risky = [](const autopilot::DecisionReason* reason) {
        return reason && reason->severity != autopilot::Severity::normal;
    };
    // The same fight has crossed back above the brain's warning threshold.
    // Don't carry a near miss through a town visit, retreat or game restart.
    if (trace.state != "Fighting" || now >= until_) low_.clear();
    if (!low_.empty() && current_ == Topic::low && life && !risky(life)) {
        text_ = std::format("Life recovered from {} to {}", low_, life->value);
        low_.clear();
        current_ = Topic::recovery;
        previous_ = Topic::quiet;
        until_ = now + 6000;
        return;
    }
    Topic topic = Topic::quiet;
    if (trace.state == "Retreating") topic = Topic::retreat;
    else if (trace.state == "Rescuing") topic = Topic::rescue;
    else if (trace.state == "Fighting") {
        if (risky(life)) topic = Topic::low;
        else if (trace.next_action == "Fight the nearby boss") topic = Topic::boss;
        else if (risky(crowd)) topic = Topic::crowd;
        else if (risky(elites)) topic = Topic::elites;
    } else if (trace.state == "Town Run" && empty) topic = Topic::town;
    else if (trace.state == "Running" && (trace.next_action.starts_with("Find and kill ") || trace.next_action.starts_with("Clear ")))
        topic = Topic::quest;
    if (std::exchange(previous_, topic) == topic || topic == Topic::quiet) return;
    auto& ready = ready_[std::size_t(topic)];
    if (now < until_ && topic <= current_) return;
    if (now < ready) {
        if (topic == Topic::low && current_ == Topic::recovery) until_ = now;
        return;
    }
    switch (topic) {
    case Topic::retreat:
        text_ = life ? std::format("Fell back at {} life", life->value) : "Fell back toward town";
        break;
    case Topic::quest:
    case Topic::rescue: text_ = trace.next_action; break;
    case Topic::low:
        low_ = life->value;
        text_ = std::format("Life hit {}{}", low_, empty ? " - no healing potions" : "");
        break;
    case Topic::boss: text_ = "Boss nearby - taking the fight"; break;
    case Topic::crowd:
        text_ = risky(elites) ? std::format("Nearby: {} total, {} elite", crowd->value, elites->value)
                              : std::format("{} monsters nearby", crowd->value);
        break;
    case Topic::elites: text_ = std::format("Engaging elites - {} nearby", elites->value); break;
    case Topic::town: text_ = "Town run - out of healing potions"; break;
    default: return;
    }
    current_ = topic;
    until_ = now + 6000;
    ready = now + (urgent() ? 12000 : 30000);
}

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
