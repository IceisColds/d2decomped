// SPDX-License-Identifier: GPL-3.0-or-later
#include "independent_party.hpp"

#include <d2s.hpp>
#include <level.hpp>
#include <world/turn_planner.hpp>

#include <algorithm>
#include <utility>

namespace d2d::autopilot {

using d2d::game::World;

void IndependentParty::prepare(World& world, bool local, bool hosting, std::function<void()> publish) {
    world.turn_done = hosting ? std::move(publish) : std::function<void()>{};
    if (hosting || !local) {
        *this = {};
        world.split_levels = hosting;
        return;
    }
    if (!requested_ && active() && d2d::game::in_town(world.level)
        && std::ranges::all_of(world.players, [&](const auto& seat) {
            return world.here(*seat) && !seat->ghost && !seat->body && seat->character.stats.get(d2d::d2s::kLife) > 0;
        })) {
        for (auto& seat : world.players) {
            seat->on_level = nullptr;
            seat->autopiloted = false;
        }
        *this = {};
    }
    if (requested_ && !active() && world.level && world.players.size() > 1
        && std::ranges::all_of(world.players, [&](const auto& seat) {
            return !seat->own_screen && !seat->away_until && !seat->ghost && !seat->body
                && (seat.get() == &world.lead() || seat->offline_follower);
        })) {
        tasks_.reserve(world.players.size());
        for (auto& seat : world.players) {
            seat->on_level = world.level;
            auto& task = tasks_.emplace_back();
            task.player = seat->id;
            task.brain.set_enabled(true);
        }
    }
    world.split_levels = active();
}

void IndependentParty::tick(World& world, const std::vector<d2d::game::Order>& orders,
                            std::uint32_t now_ms, std::uint32_t last_ms, bool drive_keyboard) {
    if (!active()) {
        world.tick(orders, now_ms, last_ms);
        return;
    }
    const int keyboard = world.lead().id;
    if (!drive_keyboard) world.lead().autopiloted = false;
    for (auto& task : tasks_) {
        if (!requested_) task.brain.return_to_town();
        task.keyboard = task.player == keyboard && drive_keyboard;
    }
    d2d::game::tick_planned(world, orders, now_ms, last_ms, [&](auto& local) {
        member_orders(world, tasks_, turn_, local);
    });
    ++turn_;
}

}  // namespace d2d::autopilot
