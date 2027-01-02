// SPDX-License-Identifier: GPL-3.0-or-later
#include "countess_trip.hpp"

#include "gear.hpp"

#include <d2s_items.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <object_ids.hpp>
#include <protocol.hpp>
#include <quests.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace d2d::autopilot {

namespace {
using namespace d2d::game;
namespace ids = d2d::rules::level_ids;
namespace panel = d2d::d2s::item_panel;
namespace place = d2d::d2s::item_location;
using d2d::d2s::Item;
using Tower = d2d::rules::TowerQuest;
}  // namespace

const char* CountessTrip::activity() const {
    switch (stage) {
    case Stage::prepare:
        switch (chore) {
        case Chore::room: return "Making room";
        case Chore::repair: return "Repairing";
        case Chore::heal: return "Healing";
        case Chore::potions: return "Buying potions";
        case Chore::scroll: return "Buying a portal scroll";
        case Chore::none: return "Getting ready";
        }
        break;
    case Stage::waypoint: return "Walking to Black Marsh";
    case Stage::tower: return "Hunting the Countess";
    case Stage::gather: return "Picking up loot";
    case Stage::recall: return "Coming home";
    case Stage::deposit: return "Stashing loot";
    case Stage::done: case Stage::stopped: return "";
    }
    return "";
}

void CountessTrip::tick(World& world, Brain& brain, bool recall, std::vector<Order>& orders) {
    if (finished() || !world.split_levels || world.runner_id != runner || !world.actor) return;
    auto* hero = world.player_by_id(runner);
    if (!hero || !world.here(*hero) || hero->own_screen || !hero->offline_follower) return;
    ++ticks;
    brain.fighter_.tick();
    if (area_ != world.level->id) {
        area_ = world.level->id;
        entered_ = ticks;
        brain.walker_.reset();
        brain.tries_ = brain.wait_ = 0;
        brain.fighter_.forget();
    }
    const bool town = in_town(world.level);
    if (!town) departed_ = true;
    if ((recall || ticks - leg_started_ > 12000 || ticks - entered_ > 3000) && stage != Stage::deposit && stage != Stage::recall) {
        stage = Stage::recall;
        reason = recall ? "recalled" : "route timeout";
    }
    if (stage == Stage::recall) brain.return_to_town();
    auto result = brain.tick_for(world, runner, Driver::independent);
    if (!result || !brain.enabled() || brain.paused()) return;
    auto& decision = *result;
    deaths = decision.status.deaths;
    // Let a portal in progress finish. Without a scroll, try an ordinary
    // route to camp. A stranded offline follower gets the same last resort
    // as a lost escort, without moving the keyboard player or spending gold.
    if (stage == Stage::recall && !town && decision.status.phase == Phase::travel) {
        auto& previous = *world.actor;
        world.act_as(*hero);
        if (++recall_ticks_ >= 30000 / int(kTickMs)) {
            const auto& camp = world.game_data->town;
            world.go_alone(&camp, camp.start.first, camp.start.second, "offline recall");
            world.act_as(previous);
            reason = "Could not return by portal. Regrouped in camp.";
            stage = Stage::stopped;
            return;
        }
        if (decision.commands.empty() && hero->pmode < 0 && hero->take_portal < 0 && !has_portal(world)
            && (hero->portal_pair >= world.portal.size() || world.portal[hero->portal_pair].level != world.level)) {
            brain.graph_.refresh(*world.game_data);
            static_cast<void>(brain.travel(snapshot_from(world), decision, ids::kRogueEncampment));
        }
        world.act_as(previous);
    }
    if (decision.status.phase == Phase::recover || decision.status.phase == Phase::travel) {
        if (stage != Stage::recall) {
            reason = deaths ? "died" : "retreated";
            stage = Stage::recall;
        }
    } else if (decision.commands.empty() && hero->pmode < 0) {
        struct Restore {
            World& world;
            World::Player& caller;
            ~Restore() { world.act_as(caller); }
        } restore{ world, *world.actor };
        world.act_as(*hero);
        const auto snap = snapshot_from(world);
        plan(world, brain, snap, decision);
    }
    if (decision.action != ClientAction::none) {
        stage = Stage::recall;
        reason = "route refused";
        return;
    }
    for (auto& command : decision.commands) orders.push_back({ runner, std::move(command) });
}

void CountessTrip::plan(World& world, Brain& brain, const Snapshot& snap, Decision& decision) {
    auto& hero = *world.actor;
    auto& commands = decision.commands;
    const auto& items = hero.character.items;
    if (stage == Stage::recall) {
        if (!snap.in_town) return;
        if (snap.store_open) commands.emplace_back(cmd::CloseTrade{});
        if (deaths) {
            // One recovery, in town. Use the ordinary equip/bag checks.
            // No field expedition, replacement equipment or bonus experience.
            if (hero.corpses.size() == 1 && !hero.held) {
                hero.corpses.front().exp = 0;
                world.take_corpse_items(0, world.now);
            }
            reason = hero.corpses.empty() ? "Died. Gear recovered in town."
                                          : "Died. Recover the remaining gear in town next game.";
            stage = Stage::stopped;
            return;
        }
        if (!killed || !reason.empty()) { stage = Stage::stopped; return; }
        stage = Stage::deposit;
        target_ = -1;
        attempts_ = 0;
    }
    if (stage == Stage::prepare) {
        const int minimum = snap.difficulty == 0 ? 10 : snap.difficulty == 1 ? 40 : 70;
        if (!snap.in_town || area_ != ids::kRogueEncampment) reason = "Start in Rogue Encampment.";
        else if (hero.held) reason = "Put down the item on the cursor first.";
        else if (!hero.corpses.empty()) reason = "Recover the old corpse first.";
        else if (snap.level < minimum) reason = "Reach level " + std::to_string(minimum) + " first.";
        else if (!waypoint_lit(world, area_))
            reason = "Unlock the Rogue Encampment waypoint first.";
        else if (prepare_town(brain.town_, snap, decision)) return;
        if (!reason.empty()) {
            if (snap.store_open) commands.emplace_back(cmd::CloseTrade{});
            stage = Stage::stopped;
            return;
        }
        for (const auto& item : items) original_.insert(item.id);
        brain.errand_ = farm_errand(world, "countess", {}, {});
        if (brain.errand_.kind != Errand::Kind::kill) {
            stage = Stage::stopped;
            reason = "The Countess is unavailable in this act or quest state.";
            return;
        }
        brain.errand_.optional = true;
        brain.graph_.refresh(*world.game_data);
        stage = waypoint_lit(world, ids::kBlackMarsh) ? Stage::tower : Stage::waypoint;
        if (!snap.running) commands.emplace_back(cmd::Run{ true });
        return;
    }
    if (stage == Stage::waypoint) {
        if (waypoint_lit(world, ids::kBlackMarsh)) {
            // The approach and hunt each have the ordinary deadline.
            // Keep the tighter per-area limit even at the waypoint.
            leg_started_ = ticks;
            stage = Stage::tower;
            return;
        }
        if (snap.in_town) {
            if (departed_) { stage = Stage::stopped; reason = "Returned before reaching Black Marsh."; return; }
            const auto route = way_to(world, brain.graph_, ids::kBlackMarsh);
            if (route.empty()) {
                stage = Stage::stopped;
                reason = "No route to Black Marsh from this act.";
                return;
            }
            if (route.front() != area_) {
                const auto* lamp = find_operate(snap, d2d::rules::operate_fn::kWaypoint);
                if (lamp && brain.to(snap, decision, lamp->x, lamp->y, 1.5f))
                    commands.emplace_back(cmd::Waypoint{ lamp->index, route.front() });
                return;
            }
        }
        // Cross the outdoor maps without clearing every pack. Fight
        // blockers and let the independent survival routine handle danger.
        if (!snap.in_town && brain.fighter_.fight(world, brain.walker_, commands, 1.5f, -1)) return;
        if (area_ == ids::kBlackMarsh) {
            // The normal interaction lights this hero's waypoint. Wait for
            // the header to confirm it before turning toward the tower.
            if (!brain.light_waypoint(snap, decision)) {
                reason = "Could not reach the Black Marsh waypoint.";
                stage = Stage::recall;
            }
        } else {
            // Skip optional detours to other lamps on this one-way walk.
            brain.unlit_.insert(area_);
            static_cast<void>(brain.travel(snap, decision, ids::kBlackMarsh));
            if (!brain.given_up_.empty() || decision.action != ClientAction::none) {
                decision.action = ClientAction::none;
                reason = "The route to Black Marsh is blocked.";
                stage = Stage::recall;
            }
        }
        return;
    }
    if (stage == Stage::tower) {
        if (snap.in_town) {
            if (departed_) { stage = Stage::stopped; reason = "returned early"; return; }
            const auto* lamp = find_operate(snap, d2d::rules::operate_fn::kWaypoint);
            if (lamp && brain.to(snap, decision, lamp->x, lamp->y, 1.5f))
                commands.emplace_back(cmd::Waypoint{ lamp->index, ids::kBlackMarsh });
            return;
        }
        if (area_ == Tower::kCellar && std::ranges::any_of(world.fight.monsters, [](const auto& enemy) {
                return enemy.super == Tower::kCountess && enemy.hit_points <= 0;
            })) {
            killed = true;
            entered_ = ticks;
            stage = Stage::gather;
            brain.walker_.reset();
            return;
        }
        const int wanted = quarry(world, brain.errand_.monster);
        if (wanted >= 0) {
            const auto& boss = world.fight.monsters.at(std::size_t(wanted));
            const float goal_x = float(boss.unit.x), goal_y = float(boss.unit.y);
            if (std::hypot(goal_x - snap.x, goal_y - snap.y) > 2.5f
                && !brain.to(snap, decision, goal_x, goal_y, 1.5f) && !commands.empty()) return;
        }
        if (brain.fighter_.fight(world, brain.walker_, commands, wanted >= 0 ? 8.f : 2.5f, wanted)) return;
        brain.kill(snap, decision, brain.errand_);
        if (!brain.given_up_.empty()) { reason = "route blocked"; stage = Stage::recall; }
        return;
    }
    const auto acquired = [&](const Item& item) {
        return item.location == place::kStored && item.panel == panel::kInventory && !original_.contains(item.id)
            && !world.by_hand.has(item) && !item.camp_locked && !is_potion(item.code) && item.code != "tsc" && item.code != "isc";
    };
    if (stage == Stage::gather) {
        if (ticks - entered_ < 20) return;
        if (ticks - entered_ > 600) { stage = Stage::recall; return; }
        const Loot::GroundItem* best = nullptr;
        float distance = 15.f;
        for (const auto& drop : world.loot.ground) {
            const auto& item = drop.item;
            if (drop.put_down || drop.gold || is_potion(item.code) || item.code == "tsc" || item.code == "isc"
                || world.by_hand.has(item) || room_in(world, panel::kInventory, item).first < 0) continue;
            const float gap = std::hypot(drop.x - snap.x, drop.y - snap.y);
            if (gap < distance) { best = &drop; distance = gap; }
        }
        if (!best || std::ranges::count_if(items, acquired) >= 4) {
            if (ticks - entered_ > 80) stage = Stage::recall;
            return;
        }
        if (distance > 2.f) static_cast<void>(brain.to(snap, decision, best->x, best->y, 1.f));
        else if (ticks % 5 == 0) commands.emplace_back(cmd::Pickup{ best->id, false });
        return;
    }
    if (stage != Stage::deposit) return;
    if (target_ >= 0 && !hero.held && std::ranges::any_of(items, [&](const Item& item) {
            return item.id == target_ && item.location == place::kStored && item.panel == panel::kStash;
        })) {
        ++stashed;
        target_ = -1;
    }
    const auto found = std::ranges::find_if(items, acquired);
    if (!hero.held && found == items.end()) {
        stage = stashed ? Stage::done : Stage::stopped;
        if (!stashed) reason = "no new loot";
        return;
    }
    if (++attempts_ > 1500 && !hero.held) { reason = "stash timeout"; stage = Stage::stopped; return; }
    const auto* stash = find_operate(snap, d2d::rules::operate_fn::kStash);
    if (!stash || !brain.to(snap, decision, stash->x, stash->y, 2.f)) return;
    if (hero.held) {
        if (hero.held->id != target_) { reason = "cursor changed"; stage = Stage::stopped; return; }
        auto [column, row] = room_in(world, panel::kStash, *hero.held);
        const bool fits = column >= 0;
        if (!fits) std::tie(column, row) = room_in(world, panel::kInventory, *hero.held);
        if (column >= 0) commands.emplace_back(cmd::ToGrid{ fits ? panel::kStash : panel::kInventory, column, row });
        if (!fits) { reason = "stash full"; stage = Stage::stopped; }
    } else if (room_in(world, panel::kStash, *found).first >= 0) {
        target_ = found->id;
        commands.emplace_back(cmd::ToCursor{ target_ });
    } else { reason = "stash full"; stage = Stage::stopped; }
}

}  // namespace d2d::autopilot
