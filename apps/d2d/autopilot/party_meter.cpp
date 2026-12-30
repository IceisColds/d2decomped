// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/party_meter.hpp"

#include <algorithm>
#include <utility>

namespace d2d::client::autopilot_ui {

void PartyMeter::begin(const std::string& leader, int difficulty) {
    finish();  // Autopilot can re-enter without going through game_ended.
    if (leader != leader_) {
        records_.clear();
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
            auto& best = entry->second;
            row.damage_best = !first && row.damage > best.damage;
            row.kills_best = !first && row.kills > best.kills;
            row.burst_best = !first && row.burst > best.burst;
            best.damage = std::max(best.damage, row.damage);
            best.kills = std::max(best.kills, row.kills);
            best.burst = std::max(best.burst, row.burst);
            summary.results.push_back(std::move(row));
        }
        // Equal damage retains name order.
        std::stable_sort(summary.results.begin(), summary.results.end(),
                         [](const auto& lhs, const auto& rhs) { return lhs.damage > rhs.damage; });
        last_ = std::move(summary);
    }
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
