// SPDX-License-Identifier: GPL-3.0-or-later
// One town visit: heal, shop, identify, stash, repair, sell, hire.
// The vendor window stays open until shopping finishes. Opening and
// closing it every tick is what flashed the store on the first playtest.
#include "autopilot.hpp"

#include <d2s_items.hpp>
#include <monster_ids.hpp>
#include <object_ids.hpp>
#include <protocol.hpp>
#include <quests.hpp>

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <utility>

namespace d2d::autopilot {

namespace {

using d2d::game::Command;
using d2d::game::cmd::Buy;
using d2d::game::cmd::CloseTrade;
using d2d::game::cmd::Identify;
using d2d::game::cmd::Interact;
using d2d::game::cmd::OpenHire;
using d2d::game::cmd::OpenTrade;
using d2d::game::cmd::Repair;
using d2d::game::cmd::Respec;
using d2d::game::cmd::ResurrectMerc;
using d2d::game::cmd::Sell;
using d2d::game::cmd::ToCursor;
using d2d::game::cmd::ToGrid;

void add(Decision& decision, Command command) {
    decision.commands.push_back(std::move(command));
}

int life_percent(const Snapshot& snap) {
    return int(snap.life * 100 / std::max<std::int64_t>(snap.max_life, 1));
}

bool need_shop(const Snapshot& snap) {
    return potion_count(snap, true) < 6 || potion_count(snap, false) < 4
        || !town_has_code(snap, "tbk") || !town_has_code(snap, "ibk");
}

bool junk_left(const Snapshot& snap) {
    for (const auto& item : snap.items) {
        if (item.location != d2d::d2s::item_location::kStored) continue;
        if (item.panel != d2d::d2s::item_panel::kInventory) continue;
        if (item_fate(item, snap.level) == ItemFate::sell) return true;
    }
    return false;
}

bool stash_left(const Snapshot& snap) {
    for (const auto& item : snap.items) {
        if (item.location != d2d::d2s::item_location::kStored) continue;
        if (item.panel != d2d::d2s::item_panel::kInventory) continue;
        if (item_fate(item, snap.level) == ItemFate::stash) return true;
    }
    return false;
}

bool gear_damaged(const Snapshot& snap) {
    for (const auto& item : snap.items)
        if (item.location == d2d::d2s::item_location::kEquipped && item.max_durability > 0
            && item.durability * 2 < item.max_durability)
            return true;
    return false;
}

bool unidentified_left(const Snapshot& snap) {
    for (const auto& item : snap.items)
        if (item_fate(item, snap.level) == ItemFate::identify) return true;
    return false;
}

const StoreGood* shop_want(const Snapshot& snap) {
    const bool want_heal = potion_count(snap, true) < 8;
    const bool want_mana = potion_count(snap, false) < 6;
    const bool want_portal = !town_has_code(snap, "tbk");
    const bool want_identify = !town_has_code(snap, "ibk");
    for (const auto& good : snap.store) {
        if (want_heal && is_healing(good.code)) return &good;
        if (want_mana && is_mana(good.code)) return &good;
        if (want_portal && good.code == "tbk") return &good;
        if (want_identify && good.code == "ibk") return &good;
        if (want_portal && good.code == "tsc" && !town_has_code(snap, "tsc")) return &good;
        if (want_identify && good.code == "isc" && !town_has_code(snap, "isc")) return &good;
    }
    return nullptr;
}

}  // namespace

void reset_town(TownMemory& town) { town = {}; }

bool town_has_code(const Snapshot& snap, std::string_view code) {
    for (const auto& item : snap.items)
        if (item.code == code) return true;
    return false;
}

bool tick_town(TownMemory& town, const Snapshot& snap, Status& status, Decision& decision) {
    if (!town.in_visit) {
        town = {};
        town.in_visit = true;
    }

    if (snap.store_open) {
        status.objective = "Town trade";
        const int items_now = int(snap.items.size());
        const auto* want = shop_want(snap);
        if (want && town.last_item_count >= 0 && items_now <= town.last_item_count)
            ++town.buys_without_gain;
        else if (want)
            town.buys_without_gain = 0;
        town.last_item_count = items_now;

        if (want && town.buys_without_gain < 3) {
            add(decision, Buy{ want->id, true });
            return false;
        }
        if (want) town.shop_failed = true;
        if (junk_left(snap)) {
            for (const auto& item : snap.items) {
                if (item.location != d2d::d2s::item_location::kStored) continue;
                if (item.panel != d2d::d2s::item_panel::kInventory) continue;
                if (item_fate(item, snap.level) != ItemFate::sell) continue;
                add(decision, Sell{ item.id });
                return false;
            }
        }
        if (gear_damaged(snap) && !town.repaired) {
            add(decision, Repair{ -1 });
            town.repaired = true;
            return false;
        }
        add(decision, CloseTrade{});
        town.shopped = true;
        town.sold = true;
        return false;
    }

    if (!town.healed) {
        if (life_percent(snap) < 90) {
            if (const auto* healer = find_npc(snap, healer_npc(snap.act))) {
                status.objective = "Heal";
                if (town.wait_ticks == 0) add(decision, Interact{ healer->index });
                ++town.wait_ticks;
                if (town.wait_ticks < 40 && life_percent(snap) < 90) return false;
            }
        }
        town.healed = true;
        town.wait_ticks = 0;
    }

    if (!town.shopped) {
        if (!need_shop(snap) && !junk_left(snap) && !gear_damaged(snap)) {
            town.shopped = true;
        } else if (town.shop_opens == 0) {
            if (const auto* vendor = find_npc(snap, potion_npc(snap.act))) {
                status.objective = "Buy potions";
                add(decision, Interact{ vendor->index });
                add(decision, OpenTrade{ vendor->index, false });
                town.shop_opens = 1;
                town.wait_ticks = 0;
                return false;
            }
            town.shopped = true;
            town.shop_failed = true;
        } else {
            // OpenTrade should have opened the store on the last tick.
            // Waiting a few ticks covers a slow walk; then give up so the
            // window cannot open and close forever.
            ++town.wait_ticks;
            if (town.wait_ticks < 8) return false;
            town.shopped = true;
            town.shop_failed = true;
        }
    }

    if (!town.identified) {
        if (unidentified_left(snap)) {
            if (const auto* cain = find_npc(snap, identify_npc(snap.act))) {
                status.objective = "Identify";
                add(decision, Interact{ cain->index });
                add(decision, Identify{});
                town.identified = true;
                return false;
            }
            for (const auto& item : snap.items) {
                if (item.code == "ibk" || item.code == "isc") {
                    add(decision, d2d::game::cmd::UseItem{ item.id });
                    town.identified = true;
                    return false;
                }
            }
        }
        town.identified = true;
    }

    if (!town.stashed) {
        if (stash_left(snap)) {
            if (const auto* stash = find_operate(snap, d2d::rules::operate_fn::kStash)) {
                for (const auto& item : snap.items) {
                    if (item.location != d2d::d2s::item_location::kStored) continue;
                    if (item.panel != d2d::d2s::item_panel::kInventory) continue;
                    if (item_fate(item, snap.level) != ItemFate::stash) continue;
                    status.objective = "Stash";
                    add(decision, Interact{ stash->index });
                    add(decision, ToCursor{ item.id });
                    add(decision, ToGrid{ d2d::d2s::item_panel::kStash, 0, 0 });
                    ++status.notable_stashed;
                    return false;
                }
            }
        }
        town.stashed = true;
    }

    if (!town.repaired && gear_damaged(snap)) {
        if (const auto* smith = find_npc(snap, repair_npc(snap.act))) {
            status.objective = "Repair";
            add(decision, Interact{ smith->index });
            add(decision, OpenTrade{ smith->index, false });
            town.shop_opens = 1;
            town.shopped = false;
            town.wait_ticks = 0;
            return false;
        }
        town.repaired = true;
    }

    if (!town.sold && junk_left(snap)) {
        if (const auto* vendor = find_npc(snap, repair_npc(snap.act))) {
            status.objective = "Sell junk";
            add(decision, Interact{ vendor->index });
            add(decision, OpenTrade{ vendor->index, false });
            town.shop_opens = 1;
            town.shopped = false;
            town.wait_ticks = 0;
            return false;
        }
        town.sold = true;
    }

    if (!town.hired) {
        if (snap.merc_hired && snap.merc_dead) {
            if (const auto* hire = find_npc(snap, hire_npc(snap.act) >= 0 ? hire_npc(snap.act) : healer_npc(snap.act))) {
                status.objective = "Resurrect mercenary";
                add(decision, Interact{ hire->index });
                add(decision, ResurrectMerc{ hire->index });
                town.hired = true;
                return false;
            }
        } else if (!snap.merc_hired && snap.gold >= 1000) {
            if (const int hire = hire_npc(snap.act); hire >= 0) {
                if (const auto* npc = find_npc(snap, hire)) {
                    status.objective = "Hire mercenary";
                    add(decision, Interact{ npc->index });
                    add(decision, OpenHire{ npc->index });
                    town.hired = true;
                    return false;
                }
            }
        }
        town.hired = true;
    }

    if (!town.respecced) {
        if (snap.act == 0 && snap.level >= 24
            && !d2d::rules::quest::bit(snap.quests, d2d::rules::kRespecQuest, 0)) {
            if (const auto* akara = find_npc(snap, d2d::rules::monster_ids::kAkara)) {
                status.objective = "Akara respec";
                add(decision, Interact{ akara->index });
                add(decision, Respec{ akara->index });
                town.respecced = true;
                return false;
            }
        }
        town.respecced = true;
    }

    return true;
}

}  // namespace d2d::autopilot
