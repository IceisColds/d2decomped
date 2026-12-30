// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "autopilot/career.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace d2d::client {

struct ActBoss {
    std::string_view name;
    int area, monster;
};

// Levels.txt and MonStats bin ids. Baal's throne form and clone have different ids.
inline constexpr std::array<ActBoss, 5> kActBosses{{
    { "Andariel", 37, 156 }, { "Duriel", 73, 211 }, { "Mephisto", 102, 242 },
    { "Diablo", 108, 243 }, { "Baal", 132, 544 }
}};

enum class Result { active, victory, retreat, death, interrupted };

// Life, loss and incoming hits stay in 256ths until displayed.
struct Battle {
    int boss = -1, difficulty = 0;
    std::int64_t millis = 0, loss = 0, incoming = 0, potions = 0;
    int life = 0, maximum = 0;
    Result result = Result::active;
    bool full = false, record = false;
    [[nodiscard]] double pace() const;
};

struct BossRecord {
    int wins = 0, retreats = 0, deaths = 0, interrupted = 0;
    std::int64_t fastest = 0, least_potions = -1, least_incoming = -1;
    double best_pace = 0;
};

struct BattleSample {
    int boss = -1, id = -1, before = 0, after = 0, maximum = 0;
    std::int64_t incoming = 0;
    int potions = 0;
    bool credited = false, dead = false, missing = false;
};

enum class Chapter { all, progress, bosses, finds, setbacks, moments, count };

struct JourneyEntry {
    std::int64_t stamp = 0;
    int difficulty = 0, level = 0;
    std::string area, title;
    Battle battle;
    Chapter chapter = Chapter::bosses;
    int place = 0;
};

class Journey {
public:
    void open(const std::filesystem::path& file, const CareerHero& hero, int difficulty, int level);
    void tick(const BattleSample& sample, int step_ms);
    void end(Result result);
    [[nodiscard]] const Battle* display() const;
    [[nodiscard]] double recent_pace() const;
    [[nodiscard]] const auto& records() const { return records_; }
    void survival(int place, std::string_view area, std::int64_t life, std::int64_t maximum);
    void visit(int place, std::string_view area, int level);
    void note(Chapter chapter, std::string_view area, std::string title);
    [[nodiscard]] std::size_t count(Chapter chapter) const;
    [[nodiscard]] const JourneyEntry& entry(Chapter chapter, std::size_t newest) const;
    [[nodiscard]] const auto& hero() const { return hero_; }
    [[nodiscard]] bool warning() const { return warning_; }
    [[nodiscard]] bool temporary() const { return file_.empty(); }

private:
    void append(JourneyEntry entry);
    void accept(JourneyEntry entry);
    void load();

    CareerHero hero_;
    std::filesystem::path file_;
    std::array<std::array<BossRecord, kActBosses.size()>, 3> records_{};
    std::vector<JourneyEntry> entries_;
    std::array<std::vector<std::size_t>, std::size_t(Chapter::count)> pages_;
    std::array<std::array<bool, 256>, 3> visited_{};
    Battle battle_;
    int difficulty_ = 0, level_ = 0, unit_ = -1, last_kill_ = -1, summary_ms_ = 0;
    bool warning_ = false;
    struct Recovery {
        int place = 0, remaining = 0, lowest = 100;
        bool above = false;
    } recovery_;
    int quiet_ticks_ = 0;
    struct Pulse { std::int64_t millis; int loss; };
    std::deque<Pulse> recent_;
    std::int64_t rolling_ = 0;
};

}  // namespace d2d::client
