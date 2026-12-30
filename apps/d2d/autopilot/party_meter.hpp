// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <party_hits.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace d2d::client::autopilot_ui {

struct PartyTotals {
    std::int64_t direct = 0, incoming = 0, kills = 0, potions = 0;
    std::int64_t hireling = 0, pets = 0, ongoing = 0;
    double raising = 0, dps = 0;
    [[nodiscard]] std::int64_t total() const { return direct + hireling + pets + ongoing; }
};

// Names survive a bench/rejoin. Never retain the World's unit pointers.
class PartyMeter {
public:
    void step();
    void hit(const std::string& name, game::HitSource source, int loss);
    void unknown(int loss);
    PartyTotals& totals(const std::string& name) { return heroes_[name].totals; }
    [[nodiscard]] PartyTotals read(const std::string& name) const;
    [[nodiscard]] std::int64_t unassigned() const { return unassigned_; }

private:
    static constexpr std::size_t kWindow = 125;   // five seconds at 25 Hz
    struct History {
        PartyTotals totals;
        std::array<std::int64_t, kWindow> buckets{};
        std::int64_t recent = 0;
    };
    std::map<std::string, History> heroes_;
    std::size_t cursor_ = 0, ticks_ = 0;
    std::int64_t unassigned_ = 0;
};

}  // namespace d2d::client::autopilot_ui
