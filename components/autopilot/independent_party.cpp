// SPDX-License-Identifier: GPL-3.0-or-later
#include "independent_party.hpp"

#include <d2s.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <world/turn_planner.hpp>

#include <algorithm>
#include <utility>

namespace d2d::autopilot {

using d2d::game::World;

bool IndependentParty::start_countess(World& world, int player) {
    if (requested_ || active() || world.split_levels || !world.level
        || world.level->id != d2d::rules::level_ids::kRogueEncampment) return false;
    const auto* hero = world.player_by_id(player);
    if (!hero || hero == &world.lead() || !hero->offline_follower || hero->held
        || std::ranges::any_of(world.players, [](const auto& seat) {
            return seat->own_screen || seat->away_until || seat->body || seat->ghost;
        })) return false;
    trip_ = {};
    trip_.runner = player;
    requested_ = true;
    return true;
}

bool IndependentParty::defer(ClientAction action) {
    if (!active() || trip_.runner < 0 || action == ClientAction::none) return false;
    if (pending_ == ClientAction::none) pending_ = action;
    requested_ = false;
    return true;
}

ClientAction IndependentParty::take_restart() {
    return active() ? ClientAction::none : std::exchange(pending_, ClientAction::none);
}

void IndependentParty::prepare(World& world, bool local, bool hosting, std::function<void()> publish) {
    world.runner_id = -1;
    world.turn_done = hosting ? std::move(publish) : std::function<void()>{};
    if (hosting || !local) {
        *this = {};
        world.split_levels = hosting;
        return;
    }
    // A recall while shopping needs one last runner turn to close the
    // trade and record the result before the in-town party is folded up.
    if (!requested_ && active() && (trip_.chore == CountessTrip::Chore::none || trip_.finished()) && d2d::game::in_town(world.level)
        && std::ranges::all_of(world.players, [&](const auto& seat) {
            return world.here(*seat) && !seat->ghost && !seat->body && seat->character.stats.get(d2d::d2s::kLife) > 0;
        })) {
        for (auto& seat : world.players) {
            seat->on_level = nullptr;
            seat->autopiloted = false;
        }
        const auto restart = pending_;
        *this = {};
        pending_ = restart;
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
    if (active()) world.runner_id = trip_.runner;
}

void IndependentParty::tick(World& world, const std::vector<d2d::game::Order>& orders,
                            std::uint32_t now_ms, std::uint32_t last_ms, bool drive_keyboard, Brain* leader) {
    if (!active()) {
        world.tick(orders, now_ms, last_ms);
        return;
    }
    const int keyboard = world.lead().id;
    if (!drive_keyboard) {
        world.lead().autopiloted = false;
        pending_ = ClientAction::none;
    }
    // A regular visit to town ends the split in prepare(). Give combat
    // thirty seconds to finish before explicitly asking for a portal.
    if (trip_.finished() && drive_keyboard) ++waiting_;
    for (auto& task : tasks_) {
        task.keyboard = task.player == keyboard && drive_keyboard;
        if (!requested_ && trip_.runner < 0) task.brain.return_to_town();
    }
    d2d::game::tick_planned(world, orders, now_ms, last_ms, [&](auto& local) {
        if (trip_.runner < 0) {
            member_orders(world, tasks_, turn_, local);
            return;
        }
        for (auto& task : tasks_) {
            if (task.player == trip_.runner && std::ranges::any_of(world.players, [&](const auto& seat) {
                    return seat->id == task.player;
                })) trip_.tick(world, task.brain, !requested_, local);
        }
        if (!world.here(world.lead()) || world.lead().id != keyboard) return;
        for (auto& task : tasks_) {
            if (task.player == trip_.runner) continue;
            if (task.player == keyboard) {
                if (!drive_keyboard) continue;
                // tick_planned has already put distant seats aside. Run the
                // regular brain here so chores, rescue and supplies are local.
                auto& pilot = leader ? *leader : task.brain;
                if (pending_ != ClientAction::none || waiting_ >= 30000 / int(d2d::game::kTickMs)
                    || (trip_.finished() && d2d::game::in_town(world.level))) {
                    task.brain.return_to_town();
                    member_orders(world, { &task, 1 }, turn_, local);
                    continue;
                }
                auto decision = pilot.tick_party(world);
                if (defer(decision.action)) continue;
                for (auto& command : decision.commands) local.push_back({ keyboard, std::move(command) });
            } else if (auto* member = world.player_by_id(task.player)) {
                task.brain.assist(world, *member, local);
            }
        }
    });
    if (trip_.finished()) requested_ = false;
    ++turn_;
}

}  // namespace d2d::autopilot
