// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "countess_trip.hpp"
#include "member_orders.hpp"

#include <cstdint>
#include <functional>
#include <vector>

namespace d2d::autopilot {

// Session-owned. Never retain seat IDs or level pointers across games.
class IndependentParty {
public:
    bool start_countess(d2d::game::World& world, int player);
    [[nodiscard]] const CountessTrip& trip() const { return trip_; }
    void request(bool enabled) { requested_ = enabled; }
    [[nodiscard]] bool requested() const { return requested_; }
    [[nodiscard]] bool active() const { return !tasks_.empty(); }
    // Between turns. Turning off waits for a living party in one town.
    void prepare(d2d::game::World& world, bool local, bool hosting, std::function<void()> publish);
    void tick(d2d::game::World& world, const std::vector<d2d::game::Order>& orders,
              std::uint32_t now_ms, std::uint32_t last_ms, bool drive_keyboard, Brain* leader = nullptr);
    bool defer(ClientAction action);
    [[nodiscard]] ClientAction take_restart();
private:
    ClientAction pending_ = ClientAction::none;
    int waiting_ = 0;
    CountessTrip trip_;
    bool requested_ = false;
    std::uint64_t turn_ = 0;
    std::vector<MemberTask> tasks_;
};

}  // namespace d2d::autopilot
