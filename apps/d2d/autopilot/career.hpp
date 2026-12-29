// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <filesystem>
#include <istream>
#include <string>
#include <string_view>

namespace d2d::client {

struct CareerHero {
    std::string name;
    int role = 0;
    bool expansion = false, hardcore = false;
    bool operator==(const CareerHero&) const = default;
};

struct CareerStats {
    using Count = std::uint64_t;
    struct Life {
        Count kills = 0, elites = 0, bosses = 0, gold = 0;
    };
    CareerHero hero;
    Life total, current, best;
    Count champions = 0, uniques = 0, supers = 0, minions = 0, deaths = 0;
    Count drops = 0, sales = 0, gold_lost = 0, experience_lost = 0;
    Count largest_drop = 0, largest_sale = 0, worst_gold_loss = 0, worst_experience_loss = 0;
    int highest_level = 0;
    bool warning = false;

    // Reuse the live totals across consecutive games with the same leader.
    void open(const std::filesystem::path& path, CareerHero leader);
    void read(std::istream& journal);
    void record(std::string_view kind, Count amount, bool boss, int level);

private:
    std::filesystem::path path_;
};

}  // namespace d2d::client
