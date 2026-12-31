// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include "stash_fixture.hpp"

#include <d2s.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <member_orders.hpp>
#include <protocol.hpp>
#include <world.hpp>

#include <array>
#include <cassert>
#include <cstdio>
#include <exception>
#include <variant>
#include <vector>

int main() try {
    using namespace d2d::autopilot;
    using namespace d2d::game;
    namespace save = d2d::d2s;
    d2d::test::StashData fixture;
    Level field;
    field.id = d2d::rules::level_ids::kBloodMoor;
    field.ds1 = d2d::ds1::Map(32, 32, 1, 1);
    field.walk.resize(160 * 160);
    World world(&fixture.data, -1, -1);
    world.enter(d2d::test::character("One"));
    auto& first = world.join(d2d::test::character("Two"));
    auto& second = world.join(d2d::test::character("Three"));
    std::array<MemberTask, 2> tasks;
    world.lead().on_level = world.level;
    for (auto& task : tasks) {
        auto& member = &task == &tasks.front() ? first : second;
        member.on_level = &field;
        member.offline_follower = true;
        member.pmode = -1;
        member.character.stats.values[save::kLife] = member.character.stats.values[save::kMaxLife] = 100 * 256;
        member.player.x = member.player.y = 5;
        task.player = member.id;
        task.brain.set_enabled(true);
        task.destination = &field;
        task.cell_x = task.cell_y = 22;
    }
    std::vector<Order> orders;
    member_orders(world, tasks, 0, orders);
    assert(orders.empty());
    world.split_levels = true;
    member_orders(world, tasks, 0, orders);
    assert(orders.empty());
    world.swap_to(&field);
    world.act_as(world.lead());
    member_orders(world, tasks, 0, orders);
    assert(orders.size() == 1 && orders.front().player == first.id && std::holds_alternative<cmd::Move>(orders.front().command));
    first.character.items.push_back(d2d::test::bag_item("hp1"));
    first.character.items.back().id = 101;
    first.character.stats.values[save::kLife] = 10 * 256;
    orders.clear();
    member_orders(world, tasks, 1, orders);
    assert(orders.size() == 2 && orders.front().player == first.id && orders.back().player == second.id);
    const auto* use = std::get_if<cmd::UseItem>(&orders.front().command);
    assert(use && use->item == 101 && std::holds_alternative<cmd::Move>(orders.back().command));
    tasks.front().brain.set_paused(true);
    tasks.back().brain.set_paused(true);
    orders.clear();
    orders.push_back({ world.lead().id, cmd::Move{ 1, 2 } });
    member_orders(world, tasks, 2, orders);
    assert(world.actor == &world.lead() && orders.size() == 1 && orders.front().player == world.lead().id);
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
