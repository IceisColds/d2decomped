// SPDX-License-Identifier: GPL-3.0-or-later
#include "member_orders.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>
#include <variant>

namespace d2d::autopilot {

void member_orders(d2d::game::World& world, std::span<MemberTask> tasks, std::uint64_t tick,
                   std::vector<d2d::game::Order>& orders, bool* shared) {
    using namespace d2d::game;
    if (!world.split_levels || !world.actor || tasks.empty()) return;
    for (std::size_t slot = 0; slot < tasks.size(); ++slot) {
        auto& task = tasks[slot];
        if (std::ranges::count(tasks, task.player, &MemberTask::player) != 1) continue;
        auto* hero = world.player_by_id(task.player);
        if (!hero || (!hero->offline_follower && !task.keyboard) || hero->own_screen || !world.here(*hero)) continue;
        auto decision = task.brain.tick_for(world, task.player, Driver::independent);
        if (!decision || decision->action != ClientAction::none || !task.brain.enabled() || task.brain.paused()) continue;
        task.defense.tick();
        if (slot == tick % tasks.size() && (!task.destination || task.destination == world.level) && decision->commands.empty()
            && (decision->status.phase == Phase::idle || decision->status.phase == Phase::town)
            && hero->pmode < 0 && !hero->held) {
            struct Restore {
                World& world;
                World::Player& previous;
                ~Restore() { world.act_as(previous); }
            } restore{ world, *world.actor };
            world.act_as(*hero);
            PathFinder::OnePlan limit(task.walker.finder(), task.defense.approach_finder(), shared);
            if (!task.destination) {
                // A guard can engage nearby enemies on its planning turn only.
                static_cast<void>(task.defense.fight(world, task.walker, decision->commands, 10.f));
            } else {
                std::vector<Command> walk;
                static_cast<void>(task.walker.to(world, walk, task.cell_x, task.cell_y, 1.f));
                for (auto& command : walk)
                    if (std::holds_alternative<cmd::Move>(command)) decision->commands.push_back(std::move(command));
            }
        }
        for (auto& command : decision->commands) orders.push_back({ task.player, std::move(command) });
    }
}

}  // namespace d2d::autopilot
