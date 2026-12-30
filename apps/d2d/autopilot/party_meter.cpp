// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/party_meter.hpp"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <locale>
#include <utility>

namespace d2d::client::autopilot_ui {

PartyCareer PartyMeter::career(const std::string& name) const {
    const auto group = records_.find(difficulty_);
    if (group == records_.end()) return {};
    const auto found = group->second.find(name);
    return found == group->second.end() ? PartyCareer{} : found->second;
}

// A failed read must never let a partial table replace the user's file.
bool PartyMeter::load() {
    std::error_code error;
    if (!std::filesystem::exists(file_, error)) return !error;
    std::ifstream input(file_);
    input.imbue(std::locale::classic());
    std::string token;
    if (!(input >> token) || token != "party-hall-v1") return false;
    Records loaded;
    while (input >> token && token == "hero") {
        int level = 0;
        std::string name;
        PartyCareer row;
        if (!(input >> level >> std::quoted(name) >> row.games >> row.damage >> row.kills
              >> row.best_damage >> row.best_kills >> row.burst >> row.damage_wins >> row.kill_wins
              >> row.burst_wins >> row.support_wins >> row.streak >> row.longest)) return false;
        if (level < 0 || level > 2 || name.empty() || row.games <= 0 || row.games > 1000000000 ||
            row.damage > 4000000000000000000LL || row.kills > 4000000000000000000LL ||
            row.best_damage < 0 || row.best_damage > row.damage || row.best_kills < 0 || row.best_kills > row.kills ||
            row.burst < 0 || row.burst > row.best_damage || row.streak < 0 || row.streak > row.longest ||
            row.longest > row.damage_wins) return false;
        for (const auto wins : { row.damage_wins, row.kill_wins, row.burst_wins, row.support_wins })
            if (wins < 0 || wins > row.games) return false;
        if (!loaded[level].emplace(std::move(name), row).second) return false;
    }
    if (token != "end" || input >> token || !input.eof()) return false;
    records_ = std::move(loaded);
    return true;
}

bool PartyMeter::save() const {
    auto temporary = file_;
    temporary += ".tmp";
    std::ofstream output(temporary);
    output.imbue(std::locale::classic());
    output << "party-hall-v1\n";
    for (const auto& [level, heroes] : records_) {
        for (const auto& [name, row] : heroes) {
            output << "hero " << level << ' ' << std::quoted(name) << ' ' << row.games << ' ' << row.damage
                   << ' ' << row.kills << ' ' << row.best_damage << ' ' << row.best_kills << ' ' << row.burst
                   << ' ' << row.damage_wins << ' ' << row.kill_wins << ' ' << row.burst_wins << ' '
                   << row.support_wins << ' ' << row.streak << ' ' << row.longest << '\n';
        }
    }
    output << "end\n";
    output.close();
    if (!output) return false;
    std::error_code error;
    std::filesystem::rename(temporary, file_, error);
    return !error;
}

void PartyMeter::awards(const PartySummary& summary) {
    if (summary.results.size() < 2) return;
    auto& records = records_[summary.difficulty];
    const auto award = [&](auto field, auto counter) {
        const auto winner = std::ranges::max_element(summary.results, {}, field);
        const auto score = (*winner).*field;
        if (score <= 0 || std::ranges::count(summary.results, score, field) != 1) return std::string{};
        ++(records.at(winner->name).*counter);
        return winner->name;
    };
    const auto champion = award(&PartyResult::damage, &PartyCareer::damage_wins);
    award(&PartyResult::kills, &PartyCareer::kill_wins);
    award(&PartyResult::burst, &PartyCareer::burst_wins);
    award(&PartyResult::raising, &PartyCareer::support_wins);
    for (const auto& row : summary.results) {
        auto& record = records.at(row.name);
        record.streak = row.name == champion ? record.streak + 1 : 0;
        record.longest = std::max(record.longest, record.streak);
    }
}

void PartyMeter::begin(const std::string& leader, int difficulty, const std::filesystem::path& file) {
    finish();  // Autopilot can re-enter without going through game_ended.
    if (file != file_) {
        file_ = file;
        records_.clear();
        last_ = {};
        dirty_ = false;
        readable_ = file_.empty() || load();
    }
    if (leader != leader_) {
        last_ = {};
        leader_ = leader;
    }
    difficulty_ = difficulty;
}

void PartyMeter::finish() {
    if (elapsed_ && (!heroes_.empty() || unassigned_)) {
        PartySummary summary{ {}, elapsed_, unassigned_, difficulty_ };
        auto& records = records_[difficulty_];
        for (const auto& [name, history] : heroes_) {
            const auto& data = history.totals;
            PartyResult row{ name, data.total(), data.kills, history.burst, history.when, data.raising };
            auto [entry, first] = records.try_emplace(name);
            auto& record = entry->second;
            ++record.games;
            record.damage += row.damage;
            record.kills += row.kills;
            row.damage_best = !first && row.damage > record.best_damage;
            row.kills_best = !first && row.kills > record.best_kills;
            row.burst_best = !first && row.burst > record.burst;
            record.best_damage = std::max(record.best_damage, row.damage);
            record.best_kills = std::max(record.best_kills, row.kills);
            record.burst = std::max(record.burst, row.burst);
            summary.results.push_back(std::move(row));
        }
        // Equal damage retains name order.
        std::stable_sort(summary.results.begin(), summary.results.end(),
                         [](const auto& lhs, const auto& rhs) { return lhs.damage > rhs.damage; });
        awards(summary);
        if (!summary.results.empty()) dirty_ = true;
        last_ = std::move(summary);
    }
    if (dirty_ && readable_ && !file_.empty()) dirty_ = !save();
    heroes_.clear();
    elapsed_ = unassigned_ = 0;
    ticks_ = cursor_ = 0;
}

void PartyMeter::step() {
    ++elapsed_;
    ticks_ = std::min(ticks_ + 1, kWindow);
    cursor_ = (cursor_ + 1) % kWindow;
    for (auto& [name, history] : heroes_)
        history.recent -= std::exchange(history.buckets[cursor_], 0);
}

void PartyMeter::unknown(int loss) {
    if (loss > 0) unassigned_ += loss;
}

void PartyMeter::hit(const std::string& name, game::HitSource source, int loss) {
    if (loss <= 0) return;
    if (name.empty() || source == game::HitSource::unknown) { unknown(loss); return; }
    auto& history = heroes_[name];
    switch (source) {
    case game::HitSource::player: history.totals.direct += loss; break;
    case game::HitSource::hireling: history.totals.hireling += loss; break;
    case game::HitSource::pet: history.totals.pets += loss; break;
    case game::HitSource::ongoing: history.totals.ongoing += loss; break;
    case game::HitSource::unknown: return;
    }
    history.recent += loss;
    // Only a hit can increase a trailing window. Keep the earliest tie.
    if (history.recent > history.burst) {
        history.burst = history.recent;
        history.when = elapsed_;
    }
    history.buckets[cursor_] += loss;
}

PartyTotals PartyMeter::read(const std::string& name) const {
    const auto found = heroes_.find(name);
    if (found == heroes_.end()) return {};
    auto row = found->second.totals;
    if (ticks_) row.dps = double(found->second.recent) * 25 / (256 * double(ticks_));
    return row;
}

}  // namespace d2d::client::autopilot_ui
