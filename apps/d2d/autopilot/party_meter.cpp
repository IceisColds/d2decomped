// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/party_meter.hpp"

#include <algorithm>
#include <utility>

namespace d2d::client::autopilot_ui {

void PartyMeter::step() {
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
