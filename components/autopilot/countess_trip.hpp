// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "autopilot.hpp"

#include <set>
#include <string>
#include <vector>

namespace d2d::autopilot {

// One trip per game. The caller owns the Brain and selects the runner's turn.
struct CountessTrip {
    enum class Stage { prepare, waypoint, tower, gather, recall, deposit, done, stopped };
    enum class Chore { none, room, repair, heal, potions, scroll };
    Chore chore = Chore::none;
    Stage stage = Stage::prepare;
    int runner = -1, ticks = 0, deaths = 0, stashed = 0;
    bool killed = false;
    std::string reason;
    [[nodiscard]] const char* activity() const;
    [[nodiscard]] bool finished() const { return stage == Stage::done || stage == Stage::stopped; }
    void tick(d2d::game::World& world, Brain& brain, bool recall, std::vector<d2d::game::Order>& orders);

private:
    bool prepare_town(TownMemory& town, const Snapshot& snap, Decision& decision);
    void plan(d2d::game::World& world, Brain& brain, const Snapshot& snap, Decision& decision);
    std::set<int> original_;
    int leg_started_ = 0, recall_ticks_ = 0;
    int entered_ = 0, area_ = -1, target_ = -1, attempts_ = 0;
    bool departed_ = false;
    bool asked_cain_ = false, weapon_checked_ = false;
};

}  // namespace d2d::autopilot
