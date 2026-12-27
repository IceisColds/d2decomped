// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "types.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>

namespace d2d::autopilot {

struct FarmTotals {
    std::int64_t active_ms = 0, completed_ms = 0, fastest_ms = 0, runs = 0, deaths = 0, chickens = 0;
    std::int64_t experience = 0, gold = 0, uniques = 0, sets = 0, high_runes = 0;
    std::int64_t rings = 0, three = 0, four = 0, five = 0, six = 0;

    [[nodiscard]] double per_hour(std::int64_t amount) const {
        return active_ms ? double(amount) * 3600000.0 / double(active_ms) : 0.0;
    }
};

struct FinderTotals {
    std::int64_t finds = 0, uniques = 0, sets = 0, high_runes = 0, rings = 0, kept_grade = 0;
};

// Observe completed simulation steps only. A game restart can happen inside a step.
class FarmStats {
public:
    void open(std::string_view leader, const std::filesystem::path& file);
    void begin(const Status& status, int difficulty, std::int64_t experience);
    void new_game();
    void finish(const Status& status, std::int64_t experience, int step_ms);
    void pickup(std::string_view finder, int quality, std::string_view code);
    void ring(const std::string& target, std::string_view finder, float score);
    void gold(std::int64_t amount);
    void save();

    [[nodiscard]] const std::string& active_target() const { return active_; }
    [[nodiscard]] const FarmTotals& session() const { return session_; }
    [[nodiscard]] const FarmTotals& lifetime() const { return lifetime_; }
    [[nodiscard]] const auto& targets() const { return targets_; }
    [[nodiscard]] const auto& finders() const { return finders_; }
    [[nodiscard]] bool save_failed() const { return failed_; }

private:
    FarmTotals session_, lifetime_;
    std::map<std::string, FarmTotals> targets_;
    std::map<std::string, FinderTotals> finders_;
    std::string active_, previous_, prefix_;
    std::filesystem::path file_;
    int runs_ = 0, deaths_ = 0, chickens_ = 0;
    std::int64_t before_ = 0, attempt_ms_ = 0, unsaved_ms_ = 0;
    bool restarted_ = false, dirty_ = false, failed_ = false;
};

}  // namespace d2d::autopilot
