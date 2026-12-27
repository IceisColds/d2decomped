// SPDX-License-Identifier: GPL-3.0-or-later
#include "farm_stats.hpp"

#include <userdir.hpp>

#include <algorithm>
#include <format>
#include <sstream>
#include <utility>
#include <vector>

namespace d2d::autopilot {
namespace {

// One versioned row per leader and target. Ignore incomplete or implausible records.
constexpr std::int64_t FarmTotals::* fields[] = {
    &FarmTotals::active_ms, &FarmTotals::completed_ms, &FarmTotals::fastest_ms,
    &FarmTotals::runs, &FarmTotals::deaths, &FarmTotals::chickens, &FarmTotals::experience,
    &FarmTotals::gold, &FarmTotals::uniques, &FarmTotals::sets, &FarmTotals::high_runes,
    &FarmTotals::rings, &FarmTotals::three, &FarmTotals::four, &FarmTotals::five, &FarmTotals::six
};

bool read_totals(const std::string& line, FarmTotals& totals) {
    std::istringstream input(line);
    constexpr std::int64_t limit = 1'000'000'000'000'000;
    for (const auto field : fields) {
        auto& value = totals.*field;
        if (!(input >> value) || value > limit || value < (field == &FarmTotals::experience ? -limit : 0)) return false;
    }
    return (input >> std::ws).eof() && totals.completed_ms <= totals.active_ms && totals.fastest_ms <= totals.completed_ms;
}

std::string encode(const FarmTotals& totals) {
    std::ostringstream line;
    for (const auto field : fields) line << totals.*field << ' ';
    return line.str();
}

}  // namespace

void FarmStats::open(std::string_view leader, const std::filesystem::path& file) {
    save();
    *this = {};
    file_ = file;
    prefix_ = "v1.";
    for (const char letter : leader) prefix_ += std::format("{:02x}", static_cast<unsigned char>(letter));
    prefix_ += '.';
    userdir::Config cfg;
    if (!file.empty()) userdir::load_cfg(file, cfg);
    for (const auto& [key, line] : cfg) {
        if (!key.starts_with(prefix_)) continue;
        const auto target = key.substr(prefix_.size());
        FarmTotals totals;
        if (!read_totals(line, totals)) continue;
        if (target == "all") lifetime_ = totals;
        else if (target.size() >= 3 && target.size() <= 64 && target[1] == '.' && target[0] >= '0' && target[0] <= '2') targets_[target] = totals;
    }
}

void FarmStats::begin(const Status& status, int difficulty, std::int64_t experience) {
    if (!status.enabled || status.paused) return;
    active_ = std::to_string(difficulty) + "." + (status.mode == Mode::farming ? status.farm_target : "leveling");
    if (active_ != previous_) attempt_ms_ = 0;
    previous_ = active_;
    before_ = experience;
    runs_ = status.runs;
    deaths_ = status.deaths;
    chickens_ = status.chickens;
}

void FarmStats::new_game() {
    if (active_.empty()) attempt_ms_ = 0;
    else restarted_ = true;
}

void FarmStats::finish(const Status& status, std::int64_t experience, int step_ms) {
    if (active_.empty()) return;
    attempt_ms_ += step_ms;
    const bool completed = status.runs > runs_;
    for (auto* totals : { &session_, &lifetime_, &targets_[active_] }) {
        totals->active_ms += step_ms;
        if (!restarted_) totals->experience += experience - before_;
        totals->deaths += std::max(0, status.deaths - deaths_);
        totals->chickens += std::max(0, status.chickens - chickens_);
        if (completed) {
            ++totals->runs;
            totals->completed_ms += attempt_ms_;
            if (!totals->fastest_ms || attempt_ms_ < totals->fastest_ms) totals->fastest_ms = attempt_ms_;
        }
    }
    if (completed || restarted_) attempt_ms_ = 0;
    restarted_ = false;
    active_.clear();
    dirty_ = true;
    unsaved_ms_ += step_ms;
    if (completed || unsaved_ms_ >= 60000) save();
}

void FarmStats::gold(std::int64_t amount) {
    if (active_.empty() || amount <= 0) return;
    for (auto* totals : { &session_, &lifetime_, &targets_[active_] }) totals->gold += amount;
}

void FarmStats::pickup(std::string_view finder, int quality, std::string_view code) {
    if (active_.empty()) return;
    const bool high = code.size() == 3 && code >= "r26" && code <= "r33" && code[2] >= '0' && code[2] <= '9';
    auto& hero = finders_[std::string(finder)];
    ++hero.finds;
    hero.uniques += quality == 7;
    hero.sets += quality == 5;
    hero.high_runes += high;
    for (auto* totals : { &session_, &lifetime_, &targets_[active_] }) {
        totals->uniques += quality == 7;
        totals->sets += quality == 5;
        totals->high_runes += high;
    }
}

void FarmStats::ring(const std::string& target, std::string_view finder, float score) {
    if (target.empty()) return;
    auto& hero = finders_[std::string(finder)];
    ++hero.rings;
    hero.kept_grade += score >= 3.f;
    for (auto* totals : { &session_, &lifetime_, &targets_[target] }) {
        ++totals->rings;
        totals->three += score >= 3.f;
        totals->four += score >= 4.f;
        totals->five += score >= 5.f;
        totals->six += score >= 6.f;
    }
    dirty_ = true;
}

void FarmStats::save() {
    if (!dirty_ || file_.empty()) return;
    std::vector<std::pair<std::string, std::string>> rows;
    rows.emplace_back(prefix_ + "all", encode(lifetime_));
    for (const auto& [target, totals] : targets_) rows.emplace_back(prefix_ + target, encode(totals));
    failed_ = !userdir::save_cfg(file_, rows);
    dirty_ = failed_;
    unsaved_ms_ = 0;
}

}  // namespace d2d::autopilot
