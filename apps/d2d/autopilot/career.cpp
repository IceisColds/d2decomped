// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/career.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <utility>

namespace d2d::client {
namespace {

template<class Integer>
bool number(std::string_view field, Integer& value) {
    const auto* end = field.data() + field.size();
    const auto result = std::from_chars(field.data(), end, value);
    return result.ec == std::errc{} && result.ptr == end;
}

}  // namespace

void CareerStats::open(const std::filesystem::path& path, CareerHero leader) {
    if (!warning && path_ == path && hero == leader) return;
    *this = {};
    hero = std::move(leader);
    path_ = path;
    std::ifstream input(path);
    if (input) read(input);
    else warning = true;
}

void CareerStats::read(std::istream& journal) {
    std::string line;
    while (std::getline(journal, line)) {
        if (journal.eof()) { warning = true; break; }  // interrupted final write
        if (line.ends_with('\r')) line.pop_back();
        std::array<std::string_view, 12> fields{};
        std::string_view rest(line);
        std::size_t index = 0;
        while (index < fields.size()) {
            const auto tab = rest.find('\t');
            fields[index++] = rest.substr(0, tab);
            if (tab == rest.npos) break;
            rest.remove_prefix(tab + 1);
        }
        if (index != fields.size() || rest != fields.back()) { warning = true; continue; }
        if (fields[1] != hero.name) continue;
        int role = 0, level = 0, difficulty = 0, area = 0;
        Count amount = 0, stamp = 0;
        const auto flag = [](std::string_view value) { return value == "0" || value == "1"; };
        if (!number(fields[0], stamp) || !number(fields[2], role) || !flag(fields[3]) || !flag(fields[4]) ||
            !number(fields[5], difficulty) || difficulty < 0 || difficulty > 2 || !number(fields[6], area) ||
            !number(fields[7], level) || level < 1 || level > 99 || !number(fields[9], amount) || amount == 0 ||
            fields[10].empty() || !flag(fields[11])) {
            warning = true;
            continue;
        }
        if (role == hero.role && (fields[3] == "1") == hero.expansion && (fields[4] == "1") == hero.hardcore)
            record(fields[8], amount, fields[11] == "1", level);
    }
    if (journal.bad()) warning = true;
}

void CareerStats::record(std::string_view kind, Count amount, bool boss, int level) {
    if (kind == "drop" || kind == "sale") {
        if (kind == "drop") {
            drops += amount;
            largest_drop = std::max(largest_drop, amount);
        } else {
            sales += amount;
            largest_sale = std::max(largest_sale, amount);
        }
        total.gold += amount;
        current.gold += amount;
        best.gold = std::max(best.gold, current.gold);
    } else if (kind == "gold_loss") {
        gold_lost += amount;
        worst_gold_loss = std::max(worst_gold_loss, amount);
    } else if (kind == "xp_loss") {
        experience_lost += amount;
        worst_experience_loss = std::max(worst_experience_loss, amount);
    } else if (amount != 1) {
        warning = true;
        return;
    } else if (kind == "death") {
        ++deaths;
        current = {};
    } else {
        const bool elite = kind == "champion" || kind == "unique" || kind == "superunique";
        if (!elite && kind != "normal" && kind != "minion") { warning = true; return; }
        champions += kind == "champion";
        uniques += kind == "unique";
        supers += kind == "superunique";
        minions += kind == "minion";
        for (auto* life : { &total, &current }) {
            ++life->kills;
            life->elites += elite;
            life->bosses += boss;
        }
        best.kills = std::max(best.kills, current.kills);
        best.elites = std::max(best.elites, current.elites);
        best.bosses = std::max(best.bosses, current.bosses);
    }
    highest_level = std::max(highest_level, level);
}

}  // namespace d2d::client
