// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <party_hits.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace d2d::client::autopilot_ui {

struct PartyTotals {
    std::int64_t direct = 0, incoming = 0, kills = 0, potions = 0;
    std::int64_t hireling = 0, pets = 0, ongoing = 0;
    double raising = 0, dps = 0;
    [[nodiscard]] std::int64_t total() const { return direct + hireling + pets + ongoing; }
};

struct PartyResult {
    std::string name;
    std::int64_t damage = 0, kills = 0, burst = 0, when = 0;
    double raising = 0;
    bool damage_best = false, kills_best = false, burst_best = false;
};

struct PartyMoment {
    std::string hero, detail;
};

struct PartySummary {
    std::vector<PartyResult> results;
    std::int64_t ticks = 0, unassigned = 0;
    int difficulty = 0;
};

struct PartyCareer {
    std::int64_t games = 0, damage = 0, kills = 0;
    std::int64_t best_damage = 0, best_kills = 0, burst = 0;
    std::int64_t damage_wins = 0, kill_wins = 0, burst_wins = 0, support_wins = 0;
    std::int64_t streak = 0, longest = 0;
};

// Names survive a bench/rejoin. Never retain the World's unit pointers.
class PartyMeter {
public:
    void begin(const std::string& leader, int difficulty, const std::filesystem::path& file = {});
    [[nodiscard]] std::string_view game_leader() const;
    [[nodiscard]] std::string damage_leader() const;
    [[nodiscard]] PartyCareer career(const std::string& name) const;
    [[nodiscard]] int difficulty() const { return difficulty_; }
    [[nodiscard]] bool saved() const { return !file_.empty() && readable_ && !dirty_; }
    std::vector<PartyMoment> finish();
    [[nodiscard]] const PartySummary& last() const { return last_; }
    void step();
    struct TickDamage { std::int64_t total = 0; int direct_peak = 0; };
    [[nodiscard]] TickDamage tick_damage(const std::string& name) const;
    // Sample after world.tick. Never retain a target or call the game RNG.
    [[nodiscard]] std::string headline(bool available);
    void hit(const std::string& name, game::HitSource source, int loss);
    void unknown(int loss);
    PartyTotals& totals(const std::string& name) { return heroes_[name].totals; }
    [[nodiscard]] PartyTotals read(const std::string& name) const;
    [[nodiscard]] std::int64_t unassigned() const { return unassigned_; }

private:
    static constexpr std::size_t kWindow = 125;   // five seconds at 25 Hz
    struct History {
        PartyTotals totals;
        int direct_peak = 0;
        bool damage_called = false, kills_called = false, burst_called = false;
        std::array<std::int64_t, kWindow> buckets{};
        std::int64_t recent = 0, burst = 0, when = 0;
    };
    using Records = std::map<int, std::map<std::string, PartyCareer>>;
    Records records_;
    std::filesystem::path file_;
    bool readable_ = true, dirty_ = false;
    bool load();
    bool save() const;
    void awards(const PartySummary& summary);
    std::string leader_, front_, streak_line_;
    std::int64_t sampled_ = 0;
    PartySummary last_;
    int difficulty_ = 0;
    std::int64_t elapsed_ = 0;
    std::map<std::string, History> heroes_;
    std::size_t cursor_ = 0, ticks_ = 0;
    std::int64_t unassigned_ = 0;
};

}  // namespace d2d::client::autopilot_ui
