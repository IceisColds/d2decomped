// SPDX-License-Identifier: GPL-3.0-or-later
// One autopilot tick: survival, town, progression, combat, loot, farm.
#include "autopilot.hpp"

#include <d2s_items.hpp>
#include <level_ids.hpp>
#include <monster_ids.hpp>
#include <object_ids.hpp>
#include <protocol.hpp>
#include <quests.hpp>
#include <quests_act5.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace d2d::autopilot {

namespace {

using d2d::game::Command;
using d2d::game::cmd::Buy;
using d2d::game::cmd::Chat;
using d2d::game::cmd::CloseTrade;
using d2d::game::cmd::Identify;
using d2d::game::cmd::Interact;
using d2d::game::cmd::Move;
using d2d::game::cmd::OpenHire;
using d2d::game::cmd::OpenTrade;
using d2d::game::cmd::Pickup;
using d2d::game::cmd::Repair;
using d2d::game::cmd::Respec;
using d2d::game::cmd::Resurrect;
using d2d::game::cmd::ResurrectMerc;
using d2d::game::cmd::Run;
using d2d::game::cmd::SelectSkill;
using d2d::game::cmd::Sell;
using d2d::game::cmd::SkillPoint;
using d2d::game::cmd::StatPoint;
using d2d::game::cmd::ToBody;
using d2d::game::cmd::ToCursor;
using d2d::game::cmd::ToGrid;
using d2d::game::cmd::UseBelt;
using d2d::game::cmd::UseSkill;
using d2d::game::cmd::Waypoint;

void add(std::vector<Command>& commands, Command command) {
    commands.push_back(std::move(command));
}

int life_percent(const Snapshot& snap) {
    return int(snap.life * 100 / std::max<std::int64_t>(snap.max_life, 1));
}

int mana_percent(const Snapshot& snap) {
    return int(snap.mana * 100 / std::max<std::int64_t>(snap.max_mana, 1));
}

bool needs_town(const Snapshot& snap) {
    if (snap.dead) return true;
    if (life_percent(snap) < 40) return true;
    if (potion_count(snap, true) < 2) return true;
    if (snap.merc_hired && snap.merc_dead) return true;
    for (const auto& item : snap.items) {
        if (item.location == d2d::d2s::item_location::kEquipped && item.max_durability > 0
            && item.durability * 4 < item.max_durability)
            return true;
        if (item_fate(item, snap.level) == ItemFate::identify) return true;
        if (item.location == d2d::d2s::item_location::kStored
            && item.panel == d2d::d2s::item_panel::kInventory
            && (item_fate(item, snap.level) == ItemFate::stash || item_fate(item, snap.level) == ItemFate::sell))
            return true;
    }
    return false;
}

bool hell_baal_done(const Snapshot& snap) {
    return snap.difficulty >= 2 && quest_done(snap.quests, d2d::rules::EveQuest::kQuest);
}

const ItemView* worn_in(const Snapshot& snap, int slot) {
    for (const auto& item : snap.items)
        if (item.location == d2d::d2s::item_location::kEquipped && item.slot == slot) return &item;
    return nullptr;
}

int body_slot_for(std::string_view code) {
    if (code == "rin") return d2d::d2s::body_location::kRightRing;
    if (code == "amu") return d2d::d2s::body_location::kNeck;
    if (code.size() >= 2 && (code[0] == 'c' || code[0] == 'b' || code[0] == 'u'))
        return d2d::d2s::body_location::kTorso;
    return d2d::d2s::body_location::kRightArm;
}

}  // namespace

void Brain::set_enabled(bool on) {
    status_.enabled = on;
    if (!on) {
        status_.paused = false;
        phase_ = Phase::idle;
        status_.objective = "Off";
    }
}

void Brain::set_paused(bool on) { status_.paused = on; }
void Brain::set_mode(Mode mode) { status_.mode = mode; }
void Brain::set_farm_target(std::string_view key) {
    for (const auto known : farm_targets()) {
        if (known == key) { status_.farm_target = std::string(key); return; }
    }
    status_.farm_target = "countess";
}
void Brain::toggle() { set_enabled(!status_.enabled); }
void Brain::toggle_pause() { if (status_.enabled) status_.paused = !status_.paused; }
void Brain::cycle_mode() { status_.mode = status_.mode == Mode::leveling ? Mode::farming : Mode::leveling; }
void Brain::cycle_farm_target() { status_.farm_target = std::string(next_farm_target(status_.farm_target)); }
void Brain::note_run() { ++status_.runs; farm_cleared_ = false; farm_ticks_ = 0; }

Decision Brain::tick(const Snapshot& snap) {
    Decision decision;
    status_.difficulty = snap.difficulty;
    status_.character_level = snap.level;
    decision.status = status_;
    if (!status_.enabled) {
        status_.objective = "Off";
        decision.status = status_;
        return decision;
    }
    if (status_.paused) {
        status_.objective = "Paused";
        decision.status = status_;
        return decision;
    }

    if (hell_baal_done(snap) && status_.mode == Mode::leveling)
        status_.mode = Mode::farming;

    if (snap.dead) {
        if (!was_dead_) ++status_.deaths;
        was_dead_ = true;
        phase_ = Phase::recover;
        status_.objective = "Resurrect";
        add(decision.commands, Resurrect{});
        decision.status = status_;
        decision.status.phase = phase_;
        return decision;
    }
    was_dead_ = false;

    if (command_gap_ > 0) --command_gap_;

    // Stuck: position barely moved while we wanted to travel.
    if (distance_cells(snap.x, snap.y, last_x_, last_y_) < 0.15f && snap.level_id == last_level_)
        ++stuck_ticks_;
    else {
        stuck_ticks_ = 0;
        recoveries_ = 0;
    }
    last_x_ = snap.x;
    last_y_ = snap.y;
    last_level_ = snap.level_id;

    const int chicken_at = snap.difficulty >= 2 ? 22 : 15;
    if (!snap.in_town && life_percent(snap) <= chicken_at) {
        phase_ = Phase::chicken;
        ++status_.chickens;
        status_.objective = "Chicken";
        if (potion_count(snap, true) > 0) {
            const int slot = belt_slot_for(snap, true, false, true);
            if (slot >= 0) add(decision.commands, UseBelt{ slot, false });
        }
        bool has_portal_item = false;
        for (const auto& item : snap.items)
            if (item.code == "tbk" || item.code == "tsc") has_portal_item = true;
        if (has_portal_item && snap.town_portal_skill > 0)
            add(decision.commands, UseSkill{ snap.town_portal_skill, snap.x, snap.y, -1, false });
        else
            decision.action = ClientAction::save_and_restart;
        decision.status = status_;
        decision.status.phase = phase_;
        return decision;
    }

    if (life_percent(snap) < 45) {
        const int slot = belt_slot_for(snap, true, false, life_percent(snap) < 20);
        if (slot >= 0) add(decision.commands, UseBelt{ slot, false });
    } else if (mana_percent(snap) < 30) {
        const int slot = belt_slot_for(snap, false, true, false);
        if (slot >= 0) add(decision.commands, UseBelt{ slot, false });
    }

    if (snap.stat_points > 0) {
        const int stat = next_stat(snap);
        if (stat >= 0) add(decision.commands, StatPoint{ stat, 1 });
    }
    const bool endgame_build = snap.level >= 24 || status_.mode == Mode::farming;
    if (snap.skill_points > 0) {
        const int skill_index = next_skill_index(snap, endgame_build);
        if (skill_index >= 0) add(decision.commands, SkillPoint{ skill_index });
    }
    if (const int aura = aura_skill(snap); aura > 0 && snap.right_skill != aura)
        add(decision.commands, SelectSkill{ aura, false });
    if (!snap.running && !snap.in_town) add(decision.commands, Run{ true });

    // Equip a clear upgrade sitting in the inventory.
    for (const auto& item : snap.items) {
        if (item.location != d2d::d2s::item_location::kStored) continue;
        if (item.panel != d2d::d2s::item_panel::kInventory) continue;
        if (!item.identified && item.quality >= 4) continue;
        const int slot = body_slot_for(item.code);
        const ItemView* worn = worn_in(snap, slot);
        ItemView empty{};
        if (wants_upgrade(worn ? *worn : empty, item) && item.quality >= 3) {
            add(decision.commands, ToCursor{ item.id });
            add(decision.commands, ToBody{ slot });
            break;
        }
    }

    const bool town_needed = snap.in_town || needs_town(snap) || snap.dead;
    if (town_needed && !snap.in_town) {
        phase_ = Phase::town;
        status_.objective = "Town";
        if (const auto* portal = snap.portals.empty() ? nullptr : &snap.portals.front()) {
            add(decision.commands, Move{ portal->first, portal->second, true });
        } else {
            bool has_portal_item = false;
            for (const auto& item : snap.items)
                if (item.code == "tbk" || item.code == "tsc") has_portal_item = true;
            if (has_portal_item)
                add(decision.commands, UseSkill{ snap.town_portal_skill, snap.x, snap.y, -1, false });
            else
                add(decision.commands, Move{ snap.x, snap.y + 4.f, true });
        }
        decision.status = status_;
        decision.status.phase = phase_;
        return decision;
    }

    if (snap.in_town) {
        phase_ = Phase::town;
        if (snap.store_open) {
            // Buy potions / tomes, sell junk, repair, then close.
            for (const auto& good : snap.store) {
                if ((is_healing(good.code) && potion_count(snap, true) < 8)
                    || (is_mana(good.code) && potion_count(snap, false) < 6)
                    || good.code == "tbk" || good.code == "ibk" || good.code == "tsc" || good.code == "isc") {
                    add(decision.commands, Buy{ good.id, true });
                    break;
                }
            }
            for (const auto& item : snap.items) {
                if (item.location != d2d::d2s::item_location::kStored) continue;
                if (item.panel != d2d::d2s::item_panel::kInventory) continue;
                if (item_fate(item, snap.level) == ItemFate::sell) {
                    add(decision.commands, Sell{ item.id });
                    break;
                }
            }
            add(decision.commands, Repair{ -1 });
            add(decision.commands, CloseTrade{});
            status_.objective = "Town trade";
            decision.status = status_;
            decision.status.phase = phase_;
            return decision;
        }

        if (life_percent(snap) < 90) {
            if (const auto* healer = find_npc(snap, healer_npc(snap.act))) {
                status_.objective = "Heal";
                add(decision.commands, Interact{ healer->index });
                decision.status = status_;
                decision.status.phase = phase_;
                return decision;
            }
        }
        if (potion_count(snap, true) < 6 || potion_count(snap, false) < 4) {
            if (const auto* vendor = find_npc(snap, potion_npc(snap.act))) {
                status_.objective = "Buy potions";
                add(decision.commands, Interact{ vendor->index });
                add(decision.commands, OpenTrade{ vendor->index, false });
                decision.status = status_;
                decision.status.phase = phase_;
                return decision;
            }
        }
        bool unidentified = false;
        for (const auto& item : snap.items)
            if (item_fate(item, snap.level) == ItemFate::identify) unidentified = true;
        if (unidentified) {
            if (const auto* cain = find_npc(snap, identify_npc(snap.act))) {
                status_.objective = "Identify";
                add(decision.commands, Interact{ cain->index });
                add(decision.commands, Identify{});
                decision.status = status_;
                decision.status.phase = phase_;
                return decision;
            }
            for (const auto& item : snap.items) {
                if (item.code == "ibk" || item.code == "isc") {
                    add(decision.commands, d2d::game::cmd::UseItem{ item.id });
                    break;
                }
            }
        }
        if (const auto* stash = find_operate(snap, d2d::rules::operate_fn::kStash)) {
            for (const auto& item : snap.items) {
                if (item.location != d2d::d2s::item_location::kStored) continue;
                if (item.panel != d2d::d2s::item_panel::kInventory) continue;
                if (item_fate(item, snap.level) != ItemFate::stash) continue;
                status_.objective = "Stash";
                add(decision.commands, Interact{ stash->index });
                add(decision.commands, ToCursor{ item.id });
                add(decision.commands, ToGrid{ d2d::d2s::item_panel::kStash, 0, 0 });
                ++status_.notable_stashed;
                decision.status = status_;
                decision.status.phase = phase_;
                return decision;
            }
        }
        bool damaged = false;
        for (const auto& item : snap.items)
            if (item.location == d2d::d2s::item_location::kEquipped && item.max_durability > 0
                && item.durability * 2 < item.max_durability)
                damaged = true;
        if (damaged) {
            if (const auto* smith = find_npc(snap, repair_npc(snap.act))) {
                status_.objective = "Repair";
                add(decision.commands, Interact{ smith->index });
                add(decision.commands, OpenTrade{ smith->index, false });
                decision.status = status_;
                decision.status.phase = phase_;
                return decision;
            }
        }
        bool junk = false;
        for (const auto& item : snap.items)
            if (item.location == d2d::d2s::item_location::kStored
                && item.panel == d2d::d2s::item_panel::kInventory
                && item_fate(item, snap.level) == ItemFate::sell)
                junk = true;
        if (junk) {
            if (const auto* vendor = find_npc(snap, repair_npc(snap.act))) {
                status_.objective = "Sell junk";
                add(decision.commands, Interact{ vendor->index });
                add(decision.commands, OpenTrade{ vendor->index, false });
                decision.status = status_;
                decision.status.phase = phase_;
                return decision;
            }
        }
        if (snap.merc_hired && snap.merc_dead) {
            if (const auto* hire = find_npc(snap, hire_npc(snap.act) >= 0 ? hire_npc(snap.act) : healer_npc(snap.act))) {
                status_.objective = "Resurrect mercenary";
                add(decision.commands, Interact{ hire->index });
                add(decision.commands, ResurrectMerc{ hire->index });
                decision.status = status_;
                decision.status.phase = phase_;
                return decision;
            }
        }
        if (!snap.merc_hired && snap.gold >= 1000) {
            if (const int hire = hire_npc(snap.act); hire >= 0) {
                if (const auto* npc = find_npc(snap, hire)) {
                    status_.objective = "Hire mercenary";
                    add(decision.commands, Interact{ npc->index });
                    add(decision.commands, OpenHire{ npc->index });
                    decision.status = status_;
                    decision.status.phase = phase_;
                    return decision;
                }
            }
        }
        // Akara respec when moving from early leveling into the mid build.
        if (snap.act == 0 && snap.level >= 24 && quest_done(snap.quests, d2d::rules::DenQuest::kQuest)
            && !endgame_build) {
            // endgame_build is already true at 24; keep the hook for a later
            // planner that tracks whether the respec was used (quest 41).
        }
        if (snap.act == 0 && snap.level >= 24
            && !d2d::rules::quest::bit(snap.quests, d2d::rules::kRespecQuest, 0)) {
            if (const auto* akara = find_npc(snap, d2d::rules::monster_ids::kAkara)) {
                status_.objective = "Akara respec";
                add(decision.commands, Interact{ akara->index });
                add(decision.commands, Respec{ akara->index });
                decision.status = status_;
                decision.status.phase = phase_;
                return decision;
            }
        }

        // Leave town toward the objective.
        int target_level = 0;
        if (status_.mode == Mode::farming) {
            target_level = farm_level(status_.farm_target);
            status_.objective = std::string(farm_name(status_.farm_target));
            phase_ = Phase::farm;
        } else {
            const int quest = next_quest(snap);
            if (quest == 0) {
                status_.mode = Mode::farming;
                target_level = farm_level(status_.farm_target);
                status_.objective = "Farming";
            } else if (snap.level < readiness_level(snap.difficulty, snap.act)
                       && snap.level + 2 < readiness_level(snap.difficulty, snap.act)) {
                target_level = farm_level_for(snap.difficulty, snap.act);
                status_.objective = std::string("Farm to ") + std::to_string(readiness_level(snap.difficulty, snap.act));
            } else {
                target_level = quest_level(quest);
                status_.objective = std::string(quest_name(quest));
                if (const int talk = quest_talk_npc(quest); talk >= 0) {
                    if (const auto* npc = find_npc(snap, talk)) {
                        add(decision.commands, Interact{ npc->index });
                        add(decision.commands, Chat{ npc->index });
                    }
                }
            }
        }
        if (const auto* waypoint = find_operate(snap, d2d::rules::operate_fn::kWaypoint)) {
            add(decision.commands, Interact{ waypoint->index });
            add(decision.commands, Waypoint{ waypoint->index, target_level });
        } else if (const auto* warp = find_warp(snap, next_hop(snap.level_id, target_level))) {
            add(decision.commands, Move{ warp->x, warp->y, true });
        } else if (!snap.warps.empty()) {
            add(decision.commands, Move{ snap.warps.front().x, snap.warps.front().y, true });
        } else {
            add(decision.commands, Move{ snap.x + 6.f, snap.y, true });
        }
        decision.status = status_;
        decision.status.phase = phase_;
        return decision;
    }

    // Field: loot valuables, fight, walk to the objective.
    for (const auto& ground : snap.ground) {
        ItemView as_item;
        as_item.code = ground.code;
        as_item.quality = ground.quality;
        as_item.identified = ground.identified;
        as_item.socketed = ground.socketed;
        as_item.location = d2d::d2s::item_location::kGround;
        const ItemFate fate = ground.gold > 0 ? ItemFate::keep : item_fate(as_item, snap.level);
        if (fate == ItemFate::sell && ground.quality < 4) continue;
        if (distance_cells(snap.x, snap.y, ground.x, ground.y) < 18.f) {
            phase_ = Phase::loot;
            status_.objective = "Loot";
            add(decision.commands, Pickup{ ground.id, false });
            decision.status = status_;
            decision.status.phase = phase_;
            return decision;
        }
    }

    if (stuck_ticks_ > 40) {
        phase_ = Phase::recover;
        ++recoveries_;
        stuck_ticks_ = 0;
        status_.objective = "Unstuck";
        if (recoveries_ >= 3) {
            bool has_portal_item = false;
            for (const auto& item : snap.items)
                if (item.code == "tbk" || item.code == "tsc") has_portal_item = true;
            if (has_portal_item)
                add(decision.commands, UseSkill{ snap.town_portal_skill, snap.x, snap.y, -1, false });
            else
                decision.action = ClientAction::save_and_restart;
        } else {
            add(decision.commands, Move{ snap.x + 3.f, snap.y - 3.f, true });
        }
        decision.status = status_;
        decision.status.phase = phase_;
        return decision;
    }

    int target_level = snap.level_id;
    if (status_.mode == Mode::farming) {
        target_level = farm_level(status_.farm_target);
        status_.objective = std::string(farm_name(status_.farm_target));
        phase_ = Phase::farm;
        ++farm_ticks_;
    } else {
        const int quest = next_quest(snap);
        if (quest == 0) {
            status_.mode = Mode::farming;
            target_level = farm_level(status_.farm_target);
            status_.objective = "Farming";
        } else if (snap.level < readiness_level(snap.difficulty, snap.act)
                   && snap.level + 2 < readiness_level(snap.difficulty, snap.act)) {
            target_level = farm_level_for(snap.difficulty, snap.act);
            status_.objective = std::string("Farm to ") + std::to_string(readiness_level(snap.difficulty, snap.act));
        } else {
            target_level = quest_level(quest);
            status_.objective = std::string(quest_name(quest));
            phase_ = Phase::quest;
        }
    }

    if (const auto* foe = nearest_hostile(snap)) {
        const float range = distance_cells(snap.x, snap.y, foe->x, foe->y);
        const bool caster = snap.character_class == 1 || snap.character_class == 2
            || snap.character_class == 6;
        if (caster && range < 3.f && life_percent(snap) < 55) {
            // Kite: step away from the nearest foe.
            phase_ = Phase::combat;
            add(decision.commands, Move{ snap.x + (snap.x - foe->x), snap.y + (snap.y - foe->y), true });
        } else if (range < 14.f) {
            phase_ = Phase::combat;
            const int skill = combat_skill(snap);
            add(decision.commands, SelectSkill{ skill, true });
            add(decision.commands, UseSkill{ skill, foe->x, foe->y, foe->id, true });
            decision.status = status_;
            decision.status.phase = phase_;
            return decision;
        }
    }

    if (snap.level_id != target_level) {
        phase_ = Phase::travel;
        if (const auto* waypoint = find_operate(snap, d2d::rules::operate_fn::kWaypoint)) {
            add(decision.commands, Interact{ waypoint->index });
        } else if (const auto* warp = find_warp(snap, next_hop(snap.level_id, target_level))) {
            add(decision.commands, Move{ warp->x, warp->y, true });
        } else if (!snap.warps.empty()) {
            // Prefer a warp that leads closer to the target id.
            const WarpView* best = &snap.warps.front();
            int best_gap = std::abs(best->destination - target_level);
            for (const auto& candidate : snap.warps) {
                const int gap = std::abs(candidate.destination - target_level);
                if (gap < best_gap) { best_gap = gap; best = &candidate; }
            }
            add(decision.commands, Move{ best->x, best->y, true });
        } else {
            add(decision.commands, Move{ snap.x + 8.f, snap.y, true });
        }
        decision.status = status_;
        decision.status.phase = phase_;
        return decision;
    }

    // On the target level: hunt remaining hostiles; a farm run ends when
    // none remain nearby or after a long clear.
    if (status_.mode == Mode::farming && (snap.monsters.empty() || farm_ticks_ > 1500)) {
        farm_cleared_ = true;
        phase_ = Phase::restart;
        status_.objective = "New game";
        decision.action = ClientAction::save_and_restart;
        decision.status = status_;
        decision.status.phase = phase_;
        return decision;
    }

    if (const auto* foe = nearest_hostile(snap)) {
        phase_ = Phase::combat;
        add(decision.commands, Move{ foe->x, foe->y, true });
    } else {
        add(decision.commands, Move{ snap.x + 5.f, snap.y + 2.f, true });
    }
    decision.status = status_;
    decision.status.phase = phase_;
    return decision;
}

}  // namespace d2d::autopilot
