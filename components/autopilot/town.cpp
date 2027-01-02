// SPDX-License-Identifier: GPL-3.0-or-later
// One town visit: corpse, heal, shop, repair, gear, stash, hire, respec.
// Each chore waits till the player has walked there. A vendor window opens
// once per shop and stays open until the shopping there is done.
#include "autopilot.hpp"
#include "charms.hpp"
#include "countess_trip.hpp"
#include "crafting.hpp"
#include "gear.hpp"
#include "mercenaries.hpp"
#include "runewords.hpp"
#include "sharing.hpp"
#include "sockets.hpp"
#include "surplus.hpp"

#include <d2s_items.hpp>
#include <inventory.hpp>
#include <item_price.hpp>
#include <level.hpp>
#include <monster_ids.hpp>
#include <object_ids.hpp>
#include <protocol.hpp>
#include <quests.hpp>
#include <town_intros.hpp>
#include <vendor.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace d2d::autopilot {

namespace {

namespace cmd = d2d::game::cmd;
namespace who = d2d::rules::monster_ids;
namespace place = d2d::d2s::item_location;
namespace panel = d2d::d2s::item_panel;
using d2d::d2s::Item;
using d2d::game::World;

constexpr int kShopTicks = 8;            // a window that hasn't opened by now won't
constexpr int kWalkTicks = 1000;         // a chore the player can't get to in this long is let go
constexpr int kMaxGambles = 3;           // per half hour, across visits and new games
constexpr int kMaxPieces = 6;            // of gear bought from one smith in a visit

struct Shop { int npc = -1; bool smith = false; bool gambles = false; bool supplies = true; };

// The shops of each act worth a visit, in order: potions and scrolls, then arms.
std::vector<Shop> shops_of(int act) {
    switch (act) {
    case 0: return { { who::kAkara }, { who::kCharsi, true }, { who::kGheed, false, true, false } };
    case 1: return { { who::kDrognan }, { 202 }, { who::kFara, true }, { 199, false, true, false } };        // Lysander, Elzix
    case 2: return { { who::kOrmus }, { who::kAlkor, false, true }, { who::kHratli, true } };
    case 3: return { { who::kJamella, false, true }, { who::kHalbu, true } };
    default: return { { who::kMalah }, { who::kLarzuk, true }, { 512, false, true, false } };                  // Anya
    }
}

int life_percent(const Snapshot& snap) { return int(snap.life * 100 / std::max<std::int64_t>(snap.max_life, 1)); }
int mana_percent(const Snapshot& snap) { return int(snap.mana * 100 / std::max<std::int64_t>(snap.max_mana, 1)); }

std::int64_t wealth(const Snapshot& snap) {
    if (!snap.world) return snap.gold;
    const auto& stats = snap.world->actor->character.stats;                    // a follower's own, while it acts
    return stats.get(d2d::d2s::kGold) + stats.get(d2d::d2s::kGoldBank);
}

int want_healing(const Snapshot& snap) { return snap.world ? potions_wanted(*snap.world, true) : 7; }
int want_mana(const Snapshot& snap) { return snap.world ? potions_wanted(*snap.world, false) : 5; }

bool short_of(const Snapshot& snap, std::string_view tome, std::string_view scroll) {
    if (!snap.world) return !town_has_code(snap, tome);
    for (const auto& item : snap.world->actor->character.items)
        if (item.code == tome) return item.quantity < 5;
    return !town_has_code(snap, scroll) || wealth(snap) > 2000;
}

ItemFate fate_in(const Snapshot& snap, const ItemView& view) {
    if (!snap.world) return item_fate(view, snap.level);
    const auto& items = snap.world->actor->character.items;
    const auto item = std::ranges::find(items, view.id, &Item::id);
    return item == items.end() ? ItemFate::keep : fate_of(*snap.world, *item);
}

int bag_item(const Snapshot& snap, ItemFate fate) {
    for (const auto& item : snap.items)
        if (item.location == place::kStored && item.panel == panel::kInventory && fate_in(snap, item) == fate) return item.id;
    return -1;
}

// Half worn; with next to nothing to pay for it, three quarters. No smith takes what's ethereal.
bool gear_worn_down(const Snapshot& snap) {
    const int part = wealth(snap) < 100 ? 4 : 2;
    return std::ranges::any_of(snap.items, [part](const ItemView& item) {
        return item.location == place::kEquipped && item.max_durability > 0 && !item.ethereal && item.durability * part < item.max_durability; });
}

// The best potion of a kind the purse runs to: the dearest whose price is a small part of it.
// Alone a larger one, and none that gives more than two thirds of what the hero can hold: heroes of 24 to 30 with
// 10,000 gold went to Diablo with the weakest there are. A set is some 30 potions: at a thirtieth of the purse each a
// Sorceress went from 58,000 gold to 700 in 50 minutes. A party's leader lends its gold.
const StoreGood* potion_for(const Snapshot& snap, bool healing) {
    constexpr std::int64_t kAlone = 80, kLeading = 150;
    const bool alone = snap.world && snap.world->players.size() < 2;
    const auto too_big = [&](const std::string& code) {
        if (!alone || !snap.game_data) return false;
        const auto drink = snap.game_data->rules.potions.find(code);
        return drink != snap.game_data->rules.potions.end()
            && (healing ? drink->second.life * 3 > snap.max_life * 2 : drink->second.mana * 3 > snap.max_mana * 2);
    };
    const std::int64_t share = alone ? kAlone : kLeading;
    const StoreGood* best = nullptr;
    int best_cost = -1;
    for (const auto& good : snap.store) {
        if (is_rejuv(good.code) || !(healing ? is_healing(good.code) : is_mana(good.code))) continue;
        int cost = 0;
        if (snap.game_data)
            if (const auto base = snap.game_data->rules.item_base.find(good.code); base != snap.game_data->rules.item_base.end()) cost = base->second.cost;
        if (best && (cost <= best_cost || cost * share > wealth(snap) || too_big(good.code))) continue;
        best = &good;
        best_cost = cost;
    }
    return best;
}

constexpr int kPlainArms = 90;                  // gold: a stack of javelins
// The healer comes before the smith: a poor fighter whose weapon goes keeps what the first potions leave for that.
// With no weapon left and enough for a plain one, none first: a javelin is 90 gold, and an Amazon with 137 to 152 bought
// potions four trips running, fought with her fists and fled, half an hour long.
int potions_first(const Snapshot& snap) {
    constexpr int kPotions = 3;
    return snap.world && unarmed(*snap.world) && wealth(snap) >= kPlainArms ? 0 : kPotions;
}
bool saves_for_arms(const Snapshot& snap) {
    return snap.world && !casts_spells(*snap.world) && penniless(*snap.world) && (unarmed(*snap.world) || weapon_failing(*snap.world));
}

// One Town Portal for whoever has none, once a few healing potions are bought: every shop with the one has the other.
// The rest of the potions first left a poor hero nothing for it. It walked home each time, up to 50 times in 200
// minutes, sold little for the time it took, and stayed poor. One, not a tome's fill: that's 500 gold and more.
int portal_purchase(const Snapshot& snap, bool required = false, std::string_view code = "tsc") {
    if (!snap.world || (!required && (has_portal(*snap.world) || potion_count(snap, true) < potions_first(snap) || saves_for_arms(snap)))) return -1;
    const auto& store = snap.world->actor->store;
    for (const auto& tab : store.tabs)
        for (const auto& good : tab)
            if (good.code == code && d2d::rules::item_price(snap.game_data->rules, good, store.npc_id, false, store.header, store.reduced) <= wealth(snap)) return good.id;
    return -1;
}

const StoreGood* shop_want(const Snapshot& snap) {
    if (saves_for_arms(snap) && potion_count(snap, true) >= potions_first(snap)) return nullptr;
    if (potion_count(snap, true) < want_healing(snap))
        if (const auto* good = potion_for(snap, true)) return good;
    if (potion_count(snap, false) < want_mana(snap))
        if (const auto* good = potion_for(snap, false)) return good;
    for (const auto& [tome, scroll] : { std::pair<std::string_view, std::string_view>{ "tbk", "tsc" }, std::pair<std::string_view, std::string_view>{ "ibk", "isc" } }) {
        if (!short_of(snap, tome, scroll)) continue;
        const bool has_tome = town_has_code(snap, tome);
        const StoreGood* found = nullptr;
        for (const auto& good : snap.store) {
            if (!has_tome && good.code == tome && (!snap.world || wealth(snap) > 600)) return &good;
            if (good.code == scroll && (has_tome || !town_has_code(snap, scroll))) found = &good;
        }
        if (found) return found;
    }
    return nullptr;
}

// Arms on the shelf better than what's worn, at a price that leaves the potions' money.
// `gear_gold` pays for them all: two fifths of the purse for half an hour (Brain::tick), never the potions' reserve.
int gear_want(const Snapshot& snap, std::int64_t& gear_gold, bool leader_stock = false, bool arms_only = false) {
    if (!snap.world) return -1;
    const auto& store = leader_stock ? snap.world->lead().store : snap.world->actor->store;
    const std::int64_t budget = std::min(gear_gold, wealth(snap) - std::int64_t(snap.level) * snap.level * 8);
    // A weapon broken for good, or past paying for: another for up to half the purse, the potions' reserve or not.
    // A poor fighter with none left in hand: the whole purse. Not a caster's, whose staff can wait.
    const bool bare = unarmed(*snap.world) && !casts_spells(*snap.world);
    const std::int64_t rearm = bare && penniless(*snap.world) ? wealth(snap) : bare || weapon_failing(*snap.world) ? std::max(budget, wealth(snap) / 2) : budget;
    int best = -1, best_price = 0;
    float best_worth = 0;
    for (const auto& tab : store.tabs)
        for (const auto& good : tab) {
            const auto* info = d2d::rules::info_of(snap.game_data->rules, good);
            if (!info || info->kind == 0 || (arms_only && info->kind != 2) || !improves(*snap.world, good)) continue;
            const int price = d2d::rules::item_price(snap.game_data->rules, good, store.npc_id, false, store.header, store.reduced);
            if (price > (info->kind == 2 ? rearm : budget)) continue;
            const float worth = gear_score(*snap.world, good);
            if (worth > best_worth) { best_worth = worth; best = good.id; best_price = price; }
        }
    gear_gold -= best_price;
    return best;
}

// What a rich character's bare finger, neck or hand is worth a gamble on.
std::int64_t reserve(const Snapshot& snap) { return 100000 + std::int64_t(snap.level) * snap.level * 60; }

bool can_gamble(const Snapshot& snap, const TownMemory& town) {
    return snap.world && snap.level >= 20 && town.gambles < kMaxGambles && town.gear_gold > 0 && wealth(snap) > reserve(snap);
}

int gamble_want(const Snapshot& snap, TownMemory& town) {
    if (!snap.world) return -1;
    const auto bare = [&](int slot) {
        return std::ranges::none_of(snap.items, [&](const ItemView& item) { return item.location == place::kEquipped && item.slot == slot; }); };
    namespace body = d2d::d2s::body_location;
    const bool ring = bare(body::kRightRing) || bare(body::kLeftRing), amulet = bare(body::kNeck);
    const auto budget = std::min(town.gear_gold, wealth(snap) - reserve(snap));
    for (const bool bare_only : { true, false }) {
        for (const auto& good : snap.store) {
            if (good.code != "amu" && good.code != "rin") continue;
            if (bare_only && !(good.code == "rin" ? ring : amulet)) continue;
            const int price = d2d::rules::gamble_price(snap.game_data->rules, good.code, snap.level, snap.world->actor->store.reduced);
            if (price <= 0 || price > budget) continue;
            town.gear_gold -= price;
            ++town.gambles;
            return good.id;
        }
    }
    return -1;
}

// Beside `npc`; true once there (or when there's no map to walk).
bool walk_to(TownMemory& town, const Snapshot& snap, Decision& decision, float goal_x, float goal_y, float radius = 2.f) {
    if (!snap.world) return true;
    if (++town.wait_ticks > kWalkTicks) return true;
    return town.walker.to(*snap.world, decision.commands, goal_x, goal_y, radius) != Walker::State::walking;
}

bool party_worn_down(World& world) {
    auto& before = *world.actor;
    const bool found = std::ranges::any_of(world.players, [&](const auto& player) {
        if (!player->offline_follower) return false;
        world.act_as(*player);
        return worn_down(world);
    });
    world.act_as(before);
    return found;
}

bool worth_a_visit(const TownMemory& town, const Snapshot& snap, const Shop& shop, bool supplies) {
    // Nothing in hand is nothing worn: with the rest whole and under 400 gold no smith was gone to.
    if (shop.smith && snap.world && unarmed(*snap.world) && !casts_spells(*snap.world) && wealth(snap) >= kPlainArms) return true;
    if (shop.smith) return gear_worn_down(snap) || (snap.world && (wealth(snap) > 400 || party_worn_down(*snap.world)));
    if (shop.gambles && can_gamble(snap, town)) return true;
    // From store level 25 no shop has plain ones (docs/research/re/store.md), and in Act 1 only Gheed has magic ones, always.
    if (snap.world && shop.npc == who::kGheed && party_lacks_javelins(*snap.world)) return true;
    if (snap.world && party_lacks_ward(*snap.world, shop.npc)) return true;
    return (supplies && shop.supplies && wealth(snap) >= 60) || bag_item(snap, ItemFate::sell) >= 0;
}

void next_shop(TownMemory& town) {
    ++town.vendor;
    town.opened = town.gambling = town.bought_gear = false;
    town.wait_ticks = town.held_ticks = town.buys_without_gain = town.pieces = 0;
    town.last_item_count = -1;
}

// The window's up: buy, sell, mend; then shut it. Always this tick's doing.
void trade(TownMemory& town, const Snapshot& snap, const Shop& shop, Status& status, Decision& decision) {
    auto& commands = decision.commands;
    status.objective = town.gambling ? "Gambling" : "Shopping";
    const int carried = int(snap.items.size());
    const bool gained = town.last_item_count < 0 || carried != town.last_item_count;
    town.last_item_count = carried;
    if (!gained) ++town.buys_without_gain;
    else town.buys_without_gain = 0;
    const bool may_buy = town.buys_without_gain < 3;
    if (const int junk = bag_item(snap, ItemFate::sell); junk >= 0 && may_buy && !town.gambling) { commands.emplace_back(cmd::Sell{ junk }); return; }
    if (snap.world && may_buy && !town.gambling)
        if (const int spear = spear_to_sell(*snap.world); spear >= 0) { commands.emplace_back(cmd::Sell{ spear }); return; }
    if (town.gambling) {
        if (may_buy && can_gamble(snap, town) && free_cells(*snap.world) >= 2) {
            if (const int want = gamble_want(snap, town); want >= 0) {
                commands.emplace_back(cmd::Buy{ want, false });
                return;
            }
        }
    } else {
        // A fighter's weapon before all else. Baal's healer had ten javelins an Amazon could use, but with her bags full three
        // potions wouldn't go in, nothing more was bought there, and seven hours long she fought with a broken one (2026-12-31).
        if (snap.world && may_buy && !town.refilling && !town.bought_gear && town.pieces < kMaxPieces && unarmed(*snap.world) && !casts_spells(*snap.world))
            if (const int weapon = gear_want(snap, town.gear_gold, false, true); weapon >= 0) {
                town.bought_gear = true;
                ++town.pieces;
                town.sold_potions |= buy_with_room(*snap.world, snap.world->actor->store, weapon, commands);
                return;
            }
        if (const int portal = may_buy ? portal_purchase(snap) : -1; portal >= 0) { commands.emplace_back(cmd::Buy{ portal, false }); return; }
        if (snap.world && may_buy && potion_count(snap, true) >= 2) {
            const int stamina = stamina_purchase(*snap.world, snap.world->actor->store);
            if (stamina >= 0) { commands.emplace_back(cmd::Buy{ stamina, false }); return; }
            const int ward = ward_purchase(*snap.world, snap.world->actor->store);
            if (ward >= 0) { commands.emplace_back(cmd::Buy{ ward, false }); return; }
        }
        if (const auto* want = shop_want(snap); want && may_buy) { commands.emplace_back(cmd::Buy{ want->id, true }); return; }
        if (shop.smith && !town.repaired) {
            // Short of the price for all of it a smith mends nothing: an Amazon with 2,481 gold and a broken spear went
            // from town to town with neither spear nor potions. The weapon alone then, and the rest for half of what's left.
            constexpr int kMostMended = 12;
            if (snap.world && town.mended < kMostMended && d2d::rules::repair_all_cost(snap.game_data->rules, snap.world->actor->store, snap.world->actor->character.items) > wealth(snap))
                if (const int worn = mend_want(*snap.world, snap.world->actor->store, weapon_failing(*snap.world) ? wealth(snap) : wealth(snap) / 2); worn >= 0) {
                    ++town.mended;
                    town.last_item_count = -1;
                    commands.emplace_back(cmd::Repair{ worn });
                    return;
                }
            town.repaired = true;
            town.last_item_count = -1;
            commands.emplace_back(cmd::Repair{ -1 });
            return;
        }
        // One better piece at a time: worn before the next is weighed (tidy_bags), the window opened again.
        if (town.bought_gear) {
            commands.emplace_back(cmd::CloseTrade{});
            town.opened = false;
            town.wait_ticks = 0;
            town.last_item_count = -1;
            return;
        }
        const bool gears_up = may_buy && !town.refilling;
        if (snap.world && gears_up)
            if (const int base = base_purchase(*snap.world, snap.world->actor->store, wealth(snap) - std::int64_t(snap.level) * snap.level * 8); base >= 0) {
                town.sold_potions |= buy_with_room(*snap.world, snap.world->actor->store, base, commands);
                return;
            }
        if (snap.world && may_buy)
            if (const int spare = javelin_purchase(*snap.world, snap.world->actor->store, wealth(snap)); spare >= 0) {
                commands.emplace_back(cmd::Buy{ spare, false });
                return;
            }
        if (snap.world && may_buy)
            if (const int weapon = guard_purchase(*snap.world, snap.world->actor->store, (wealth(snap) - std::int64_t(snap.level) * snap.level * 8) / 2); weapon >= 0) {
                commands.emplace_back(cmd::Buy{ weapon, false });
                return;
            }
        if (snap.world && gears_up)
            if (const int armour = guard_armour_purchase(*snap.world, snap.world->actor->store, (wealth(snap) - std::int64_t(snap.level) * snap.level * 8) / 4); armour >= 0) {
                commands.emplace_back(cmd::Buy{ armour, false });
                return;
            }
        if (gears_up && town.pieces < kMaxPieces)
            if (const int want = gear_want(snap, town.gear_gold); want >= 0) {
                town.bought_gear = true;
                ++town.pieces;
                town.sold_potions |= buy_with_room(*snap.world, snap.world->actor->store, want, commands);
                return;
            }
    }
    // The followers buy from this window too, one thing at a time (Brain::assist).
    // One still on the way is waited for: the window shut on whoever wasn't beside the leader as it opened.
    if (snap.world && !town.gambling) {
        const int held = town.held_ticks++;
        if (held < kPartyShopTicks + kPartyShopWait && follower_buying(*snap.world, held < kPartyShopWait ? kPartyShopCall : kPartyShopReach)) return;
    }
    commands.emplace_back(cmd::CloseTrade{});
    if (shop.gambles && !town.gambling && can_gamble(snap, town)) {
        town.gambling = true;                                // the same vendor, his other list
        town.opened = false;
        town.last_item_count = -1;
        town.buys_without_gain = 0;
        return;
    }
    next_shop(town);
}

enum class Visit { walking, missing, opened };

Visit open_vendor(TownMemory& town, const Snapshot& snap, Decision& decision, int merchant, const Spot& spot, bool gamble) {
    if (!walk_to(town, snap, decision, spot.first, spot.second)) return Visit::walking;
    const auto* vendor = find_npc(snap, merchant);
    if (!vendor) return Visit::missing;
    decision.commands.emplace_back(cmd::OpenTrade{ vendor->index, gamble });
    return Visit::opened;
}

bool shopping(TownMemory& town, const Snapshot& snap, Status& status, Decision& decision) {
    const auto shops = shops_of(snap.act);
    const auto* current = std::size_t(town.vendor) < shops.size() ? &shops[std::size_t(town.vendor)] : nullptr;
    if (snap.store_open) {
        trade(town, snap, current ? *current : Shop{}, status, decision);
        return true;
    }
    if (std::size_t(town.vendor) >= shops.size() && town.sold_potions && !std::exchange(town.refilling, true)) town.vendor = 0;
    while (std::size_t(town.vendor) < shops.size()) {
        const auto& shop = shops[std::size_t(town.vendor)];
        const bool supplies = (snap.world && party_short_of_potions(*snap.world)) || (snap.world && stamina_needed(*snap.world) > 0) || potion_count(snap, true) < want_healing(snap) - 2 || potion_count(snap, false) < want_mana(snap) - 2
            || short_of(snap, "tbk", "tsc") || short_of(snap, "ibk", "isc");
        const auto spot = whereabouts(snap, shop.npc);
        if (!spot || (town.refilling && (shop.smith || shop.gambles)) || (!town.opened && !worth_a_visit(town, snap, shop, supplies))) { next_shop(town); continue; }
        if (town.bought_gear) {                              // still in the bags: no more of that
            town.bought_gear = false;
            if (bag_item(snap, ItemFate::wear) >= 0) { next_shop(town); continue; }
        }
        status.objective = shop.smith ? "Smith" : "Shopping";
        if (!town.opened) {
            const auto visit = open_vendor(town, snap, decision, shop.npc, *spot, town.gambling);
            if (visit == Visit::walking) return true;
            if (visit == Visit::missing) { next_shop(town); continue; }
            town.opened = true;
            town.wait_ticks = 0;
            return true;
        }
        if (++town.wait_ticks < kShopTicks) return true;
        next_shop(town);                                     // it never opened: not asked again this visit
    }
    return false;
}

bool own_corpse(TownMemory& town, const Snapshot& snap, Status& status, Decision& decision) {
    if (!snap.world) return false;
    const auto& corpses = snap.world->actor->corpses;
    for (std::size_t index = 0; index < corpses.size(); ++index) {
        if (corpses[index].level != snap.world->level) continue;
        status.objective = "Picking up the corpse";
        if (town.moves > 400) return false;
        if (walk_to(town, snap, decision, corpses[index].x, corpses[index].y, 1.5f) && town.moves++ % 15 == 0)
            decision.commands.emplace_back(cmd::Interact{ -3000 - int(index) });
        return true;
    }
    return false;
}

std::optional<Spot> stash_spot(const Snapshot& snap) {
    if (const auto* seen = find_operate(snap, d2d::rules::operate_fn::kStash)) return Spot{ seen->x, seen->y };
    return placed_operate(*snap.world->game_data, *snap.world->level, d2d::rules::operate_fn::kStash, snap.x, snap.y);
}

// Keepsakes into the stash, spare gold with them, runes into a base that
// waits for them.
bool stashing(TownMemory& town, const Snapshot& snap, Status& status, Decision& decision) {
    if (town.stashed || !snap.world) return false;
    auto& world = *snap.world;
    const auto& lead = *world.actor;
    const auto stash = stash_spot(snap);
    const std::int64_t spare = spare_gold(world);
    const int keepsake = bag_item(snap, ItemFate::stash);
    const auto words = runeword_plan(world);
    if (!stash || town.moves > 60 || (!lead.held && keepsake < 0 && !party_spare_gold(world) && words.base < 0)) { town.stashed = true; return false; }
    status.objective = "Stash";
    if (!walk_to(town, snap, decision, stash->first, stash->second)) return true;
    ++town.moves;
    if (spare > 0) decision.commands.emplace_back(cmd::StashGold{ int(spare), true });
    if (words.base >= 0 && !words.runes.empty() && !lead.held) {
        // All in one go, so nothing else sees a base half filled.
        for (const int rune : words.runes) {
            decision.commands.emplace_back(cmd::ToCursor{ rune });
            decision.commands.emplace_back(cmd::Socket{ words.base });
        }
        ++status.notable_stashed;
        return true;
    }
    if (lead.held) {
        auto [column, row] = room_in(world, panel::kStash, *lead.held);
        const bool fits = column >= 0;
        if (!fits) std::tie(column, row) = room_in(world, panel::kInventory, *lead.held);
        if (column < 0) {
            if (lay_down(*snap.world, decision.commands)) return true;
            town.stashed = true;                                   // a person's, and nothing may go for it
            return false;
        }
        decision.commands.emplace_back(cmd::ToGrid{ fits ? panel::kStash : panel::kInventory, column, row });
        if (fits) ++status.notable_stashed;
        else town.stashed = true;                                  // full
        return true;
    }
    if (keepsake < 0) { town.stashed = true; return false; }
    const auto& item = *std::ranges::find(lead.character.items, keepsake, &Item::id);
    if (surplus(world, item)) {
        if (town.sent == keepsake) { town.stashed = true; return false; }     // it wasn't taken
        town.sent = keepsake;
        for (auto& order : send_surplus(world, item)) decision.commands.push_back(std::move(order));
        ++status.notable_stashed;
        return true;
    }
    decision.commands.emplace_back(cmd::ToCursor{ keepsake });
    return true;
}

// Out of the stash what somebody has grown into. Handed round from the leader's bags at once (share_gear).
bool fetching(TownMemory& town, const Snapshot& snap, Status& status, Decision& decision) {
    constexpr int kMostPieces = 12;
    if (town.fetched >= kMostPieces || !snap.world || snap.store_open || town.vendor > 0 || town.opened || snap.world->actor->held) return false;
    if (town.fetch_piece < 0) town.fetch_piece = grown_into(*snap.world).item;       // weighed on everyone: once a piece
    const auto stash = town.fetch_piece < 0 ? std::nullopt : stash_spot(snap);
    if (!stash) { town.fetched = kMostPieces; return false; }
    status.objective = "Stash";
    if (!walk_to(town, snap, decision, stash->first, stash->second)) return true;
    ++town.fetched;
    town.fetch_piece = -1;
    town.shared = false;
    town.wait_ticks = 0;
    for (auto& order : grown_into(*snap.world).orders) decision.commands.push_back(std::move(order));
    return true;
}

// Out of the stash what nobody wears, for the shops that come next, as much as the bags hold.
bool unstashing(TownMemory& town, const Snapshot& snap, Status& status, Decision& decision) {
    constexpr int kMostPieces = 12;
    if (town.unstashed >= kMostPieces || !snap.world || snap.store_open || town.vendor > 0 || town.opened || snap.world->actor->held) return false;
    auto& world = *snap.world;
    const auto& items = world.actor->character.items;
    if (town.stash_piece < 0) town.stash_piece = stash_junk(world);          // weighed on everyone: once a piece
    const int junk = town.stash_piece;
    const auto item = std::ranges::find(items, junk, &Item::id);
    const auto stash = junk < 0 ? std::nullopt : stash_spot(snap);
    const auto [column, row] = stash && item != items.end() ? room_in(world, panel::kInventory, *item) : std::pair{ -1, -1 };
    if (column < 0) { town.unstashed = kMostPieces; return false; }
    status.objective = "Stash";
    if (!walk_to(town, snap, decision, stash->first, stash->second)) return true;
    ++town.unstashed;
    town.stash_piece = -1;
    town.wait_ticks = 0;
    decision.commands.emplace_back(cmd::ToCursor{ junk });
    decision.commands.emplace_back(cmd::ToGrid{ panel::kInventory, column, row });
    return true;
}

// Larzuk's reward goes into the polearm for the leader's Insight.
bool socketing(TownMemory& town, const Snapshot& snap, Status& status, Decision& decision) {
    constexpr int kSocketTicks = 50, kAskTicks = 25;
    if (snap.act != 4 || !snap.world || town.socket_ticks >= kSocketTicks || !sockets_waiting(*snap.world, snap.difficulty)) return false;
    const int base = socketing_base(*snap.world);
    const auto spot = whereabouts(snap, who::kLarzuk);
    if (base < 0 || !spot || snap.world->actor->held) return false;
    status.objective = "Larzuk's sockets";
    if (!walk_to(town, snap, decision, spot->first, spot->second)) return true;
    const auto* larzuk = find_npc(snap, who::kLarzuk);
    if (town.socket_ticks++ % kAskTicks == 0 && larzuk) {
        decision.commands.emplace_back(cmd::ToCursor{ base });
        decision.commands.emplace_back(cmd::Imbue{ larzuk->index, base });
    }
    town.wait_ticks = 0;
    return true;
}

bool hiring(TownMemory& town, const Snapshot& snap, Status& status, Decision& decision) {
    if (town.hired) return false;
    town.hired = true;
    const auto spot = whereabouts(snap, hire_npc(snap.act));
    if (!spot || !snap.world) return false;
    auto& world = *snap.world;
    const bool revive = snap.merc_hired && snap.merc_dead;
    // In Nightmare, Act 2's guard with Holy Freeze in place of whoever's along, but one who wears a person's gifts stays.
    const auto freezes = [&](int hire_id, int level) { return guard_with(world, hire_id, level, "Holy Freeze"); };
    const auto& header = world.actor->character.header;
    const int merc_level = d2d::rules::merc_stats(world.game_data->rules, header.expansion(), header.merc_type, header.merc_exp).level;
    constexpr int kLevelsLost = 5;                  // at the most, for the aura
    const bool ours = snap.merc_hired && outfitted_here(world, *world.actor);
    // In Normal, one far under its hero for a new one, which costs a few hundred gold. A weak one falls within a minute
    // or so and earns no levels: nine heroes alone came to Act 2 at 12 to 15 with one of 5 to 7. A guard isn't let go for a rogue.
    constexpr int kLevelsBehind = 4;
    const bool behind = ours && header.active_difficulty() == 0
        && (snap.act == 1 || (snap.act == 0 && !guard_with(world, int(header.merc_type), merc_level, {})));
    const bool swap = behind || (ours && snap.act == 1 && header.active_difficulty() == 1 && !freezes(int(header.merc_type), merc_level));
    const std::int64_t trip = trip_cost(world.actor->character.stats);
    int name = -1;
    const std::int64_t revival = revival_price(world);
    std::int64_t price = revival;
    bool together = price * 2 > wealth(snap);       // the followers chip in
    if (!revive || swap) {
        // Nobody along: the strongest the purse runs to. Act 1's rogues join
        // once Blood Raven's dead or a character's level 8 (kashya's menu).
        if ((snap.merc_hired && !swap) || (snap.act == 0 && snap.level < 8 && !d2d::rules::quest::bit(snap.quests, d2d::rules::BurialQuest::kQuest, 0))) return false;
        world.hire_list(snap.act);
        // Nightmare's first hire is the freezing one too, or it's paid for twice.
        const bool cold = snap.act == 1 && header.active_difficulty() == 1;
        bool best_freezes = false;
        int best_level = 0;
        for (const auto& offer : world.hire_offers(snap.act)) {
            const bool frozen = cold && freezes(offer.id, offer.level);
            // The guard for Insight is everyone's mana: everyone pays for him.
            const bool dear = std::int64_t(offer.cost) * 3 > wealth(snap) * 2;
            if (dear && !(frozen && polearm_lacks_guard(world) && offer.cost + trip <= wealth(snap) + party_spare(world))) continue;
            if (frozen != best_freezes ? best_freezes : offer.level < best_level) continue;
            // One that fell isn't brought back when a new one about as good costs less: 1,680 gold at level 15, not 665.
            const bool cheaper = revive && offer.cost < revival && offer.level + 1 >= merc_level;
            if (behind && offer.level < merc_level + kLevelsBehind && !cheaper) continue;
            if (swap && !behind && (!freezes(offer.id, offer.level) || offer.level + kLevelsLost < merc_level)) continue;
            best_freezes = frozen;
            best_level = offer.level;
            name = offer.name;
            price = offer.cost;
            together = dear;
        }
        if (name < 0 && !revive) return false;
    }
    // The gold is for the guard who'll hold Insight, not for bringing back another.
    if (name < 0 && (polearm_lacks_guard(world) || !affords_revival(snap, town.short_lives))) return false;
    status.objective = name < 0 ? "Reviving the mercenary" : "Hiring a mercenary";
    town.hired = false;
    if (!walk_to(town, snap, decision, spot->first, spot->second)) return true;
    town.hired = true;
    town.wait_ticks = 0;
    const auto* npc = find_npc(snap, hire_npc(snap.act));
    // Only here: on the way it would go back to whoever's short (share_gold).
    if (!npc || (together && !pool_gold(world, price + trip))) return false;
    if (name < 0) decision.commands.emplace_back(cmd::ResurrectMerc{ npc->index });
    else decision.commands.emplace_back(cmd::Hire{ name });
    return true;
}

// The followers take on or bring back their own while the leader stands by (own_mercenary).
bool party_hiring(TownMemory& town, const Snapshot& snap, Status& status, Decision& decision) {
    if (town.party_hired || !snap.world) return false;
    const auto spot = whereabouts(snap, hire_npc(snap.act));
    if (!spot || !party_wants_mercenary(*snap.world)) return false;
    status.objective = "Mercenaries for the party";
    if (!walk_to(town, snap, decision, spot->first, spot->second)) return true;
    town.wait_ticks = 0;
    constexpr int kHireTicks = 250;
    if (++town.hire_ticks > kHireTicks) town.party_hired = true;
    return true;
}

bool respeccing(TownMemory& town, const Snapshot& snap, Status& status, Decision& decision) {
    if (status.build != Build::automatic || town.respecced || snap.act != 0 || !(wants_respec(snap) || (snap.world && party_wants_respec(*snap.world)))) return false;
    const auto spot = whereabouts(snap, who::kAkara);
    if (!spot) return false;
    status.objective = "Akara: skills reset";
    if (!walk_to(town, snap, decision, spot->first, spot->second)) return true;
    const auto* akara = find_npc(snap, who::kAkara);
    if (!akara) { town.respecced = true; return false; }
    if (wants_respec(snap)) { decision.commands.emplace_back(cmd::Respec{ akara->index }); return true; }
    if (++town.respec_ticks > 250) town.respecced = true;    // the followers ask for theirs (own_reward)
    return true;
}

}  // namespace

// d2d's own (game.exe has no offline party): a follower spends what it has on
// the best upgrade the leader's open shop has, past the potions' reserve, and
// buys nothing more while an unworn piece waits in its bags.
int party_gear_want(const Snapshot& snap) {
    if (!snap.world || bag_item(snap, ItemFate::wear) >= 0) return -1;
    std::int64_t budget = wealth(snap);
    if (const int base = base_purchase(*snap.world, snap.world->lead().store, budget - std::int64_t(snap.level) * snap.level * 8); base >= 0) return base;
    if (const int want = gear_want(snap, budget, true); want >= 0) return want;
    return javelin_purchase(*snap.world, snap.world->lead().store, budget);
}

int revival_price(const World& world) {
    const auto& lead = *world.actor;
    const auto& header = lead.character.header;
    return d2d::rules::merc_resurrect_cost(d2d::rules::merc_stats(world.game_data->rules, header.expansion(), header.merc_type, header.merc_exp).level);
}

bool affords_revival(const Snapshot& snap, int short_lives) {
    if (!snap.world) return false;
    const auto& world = *snap.world;
    const std::int64_t price = revival_price(world);
    // One who falls again within minutes, time after time, took all a party had in Hell, 28,000 gold a go. A hero alone
    // has him back all the same: eight of ten in Nightmare had him a quarter of the time or less, most with Insight in his
    // hand, on 100,000 gold.
    constexpr int kShortLives = 2, kPricesHeld = 8;
    if (world.players.size() > 1 && short_lives >= kShortLives && gold_each(world) * std::ssize(world.players) < price * kPricesHeld) return false;
    // Insight's mana is the whole party's: everyone pays to have that one back, as soon as it leaves a trip's potions.
    return price * 2 <= wealth(snap) || (guard_for_insight(world) && price + trip_cost(world.actor->character.stats) <= wealth(snap) + party_spare(world));
}

// What's left for gear stays: a new game's visit isn't a new budget.
void reset_town(TownMemory& town) {
    const auto gear_gold = town.gear_gold;
    const int gambles = town.gambles, short_lives = town.short_lives;
    town = {};
    town.short_lives = short_lives;
    town.gear_gold = gear_gold;
    town.gambles = gambles;
}

bool wants_respec(const Snapshot& snap) {
    return d2d::rules::quest::bit(snap.quests, d2d::rules::kRespecQuest, 1) && gains_by_reset(snap);
}

bool party_wants_respec(World& world) {
    auto& before = *world.actor;
    bool found = false;
    for (const auto& player : world.players) {
        if (player.get() != &world.lead() && !player->offline_follower) continue;
        world.act_as(*player);
        auto snap = snapshot_from(world);
        namespace quest = d2d::rules::quest;
        const auto& bits = world.quests();
        found = found || ((quest::bit(bits, d2d::rules::kRespecQuest, 1) || quest::bit(bits, d2d::rules::DenQuest::kQuest, 1)) && gains_by_reset(snap));
    }
    world.act_as(before);
    return found;
}

// Whether an NPC has more to say to the acting hero than who he is: an introduction waits for nobody.
static bool has_word(World& world, int npc_class) {
    const auto& hero = *world.actor;
    return world.quest_talk(npc_class, false).size()
        > d2d::rules::TownIntros::talk(world.quests(), world.town_intros(), npc_class, hero.character.header.cls).size();
}

std::vector<d2d::game::Command> own_reward(World& world) {
    namespace quest = d2d::rules::quest;
    auto& hero = *world.actor;
    if (hero.held || hero.pmode >= 0 || hero.ghost || hero.body) return {};
    for (const auto& item : hero.character.items)
        if (item.location == place::kStored && item.panel == panel::kInventory && (item.code == "ass" || item.code == "xyz" || item.code == "tr2")) return { cmd::UseItem{ item.id } };
    if (!d2d::game::in_town(world.level)) return {};
    for (std::size_t npc = 0; npc < world.level->npcs.size() && npc < world.npc_states.size(); ++npc) {
        const auto& townsman = world.level->npcs[npc];
        const auto& state = world.npc_states[npc];
        if (townsman.root == "objects" || state.hidden) continue;
        const float npc_x = townsman.path.empty() ? townsman.x : state.x, npc_y = townsman.path.empty() ? townsman.y : state.y;
        if (std::hypot(npc_x - hero.player.x, npc_y - hero.player.y) > 5.f) continue;
        if (townsman.hc_idx == who::kAkara && wants_respec(snapshot_from(world))) return { cmd::Respec{ int(npc) } };
        if (!has_word(world, townsman.hc_idx)) continue;
        world.act_as(world.lead());
        const bool leaders = has_word(world, townsman.hc_idx);                        // it speaks first
        world.act_as(hero);
        if (leaders) continue;
        std::vector<d2d::game::Command> heard;                                        // all of them: a greeting never runs out
        for (const auto& line : world.quest_talk(townsman.hc_idx, false)) heard.emplace_back(cmd::QuestMessage{ int(npc), line.string });
        return heard;
    }
    return {};
}

bool town_has_code(const Snapshot& snap, std::string_view code) {
    return std::ranges::contains(snap.items, code, &ItemView::code);
}

bool tidy_bags(const Snapshot& snap, Decision& decision) {
    if (!snap.world) return false;
    auto& world = *snap.world;
    const auto& lead = *world.actor;
    auto& commands = decision.commands;
    if (lead.held) {
        const auto [column, row] = room_in(world, panel::kInventory, *lead.held);
        if (column >= 0) commands.emplace_back(cmd::ToGrid{ panel::kInventory, column, row });
        else return lay_down(world, commands);
        return true;
    }
    const auto& items = lead.character.items;
    const auto stored = [](const Item& item) { return item.location == place::kStored && item.panel == panel::kInventory; };
    const auto reader = std::ranges::find_if(items, [&](const Item& item) { return (item.code == "ibk" && item.quantity > 0) || item.code == "isc"; });
    for (const auto& item : items) {
        if (!stored(item)) continue;
        if (!item.identified && reader != items.end()) { commands.emplace_back(cmd::IdentifyWith{ reader->id, item.id }); return true; }
        if (item.code == "tsc" || item.code == "isc") {                  // a scroll into its tome
            const auto book = std::ranges::find_if(items, [&](const Item& tome) { return d2d::rules::tome_takes(world.game_data->rules, item, tome); });
            if (book != items.end()) {
                commands.emplace_back(cmd::ToCursor{ item.id });
                commands.emplace_back(cmd::ScrollToBook{ book->id });
                return true;
            }
        }
    }
    for (auto* chore : { &arm_mercenary, &make_word, &fill_socket, &use_cube })
        if (const auto orders = chore(world); !orders.empty()) { commands.insert(commands.end(), orders.begin(), orders.end()); return true; }
    if (equip_upgrade(world, commands)) return true;
    if (d2d::game::in_town(world.level) && settle_charm(world, commands)) return true;
    // Potions to the belt: healing in columns 0 and 1, mana in 2 and 3, as
    // long as a box is free.
    const int boxes = world.game_data->belts[std::size_t(d2d::game::belt_index(*world.game_data, items))].boxes;
    const int in_belt = int(std::ranges::count(items, int(place::kBelt), &Item::location));
    if (in_belt < boxes)
        for (const auto& item : items)
            if (stored(item) && is_potion(item.code) && (is_healing(item.code) || is_mana(item.code))) {
                if (d2d::rules::belt_box(world.game_data->rules, items, item, boxes) < 0) continue;
                commands.emplace_back(cmd::AutoBelt{ item.id });
                return true;
            }
    return false;
}

static void visit_healer(TownMemory& town, const Snapshot& snap, Decision& decision, const Spot& spot) {
    // The talk's own walk goes round what's between them (Akara's fire): called back to the near side each tick,
    // an Amazon at 22 life of 89 was never healed and left town like that 900 times in one game.
    if (town.heal_ticks % 25 != 0 && ++town.wait_ticks < kWalkTicks) {
        ++town.heal_ticks;
        return;
    }
    if (!walk_to(town, snap, decision, spot.first, spot.second)) return;
    const auto* healer = find_npc(snap, healer_npc(snap.act));
    if (town.heal_ticks++ % 25 == 0 && healer) decision.commands.emplace_back(cmd::Interact{ healer->index });
}

// A runner uses its own pack and purse. Do not start the party-wide visit:
// it can share valuables, socket runes, outfit mercenaries and gamble.
bool CountessTrip::prepare_town(TownMemory& town, const Snapshot& snap, Decision& decision) {
    auto& world = *snap.world;
    const auto& hero = *world.actor;
    const auto& items = hero.character.items;
    auto& commands = decision.commands;
    const auto packed = [](const Item& item) { return item.location == place::kStored && item.panel == panel::kInventory; };
    const auto healing = [](const Item& item) { return is_healing(item.code) || is_rejuv(item.code); };
    const int drinks = int(std::ranges::count_if(items, [&](const Item& item) {
        return (item.location == place::kBelt || packed(item)) && healing(item);
    }));
    const bool portal = std::ranges::any_of(items, [&](const Item& item) {
        return packed(item) && (item.code == "tsc" || (item.code == "tbk" && item.quantity > 0));
    });
    // A Barbarian can wear out a starter axe fighting to the tower while
    // a better weapon sits unidentified in the pack. Check once, before
    // making room. Cain is optional and only used when the service is free.
    if (!weapon_checked_ && !snap.store_open && hero.character.character_class == d2d::d2s::kBarbarian
        && !fills_both(world, hero) && std::ranges::none_of(items, [](const Item& item) {
            return item.location == place::kEquipped && item.slot == d2d::d2s::body_location::kRightArm && item.camp_locked;
        })) {
        constexpr int quest = d2d::rules::CainQuest::kQuest;
        const bool free = d2d::rules::quest::bit(world.quests(), quest, 0) || d2d::rules::quest::bit(world.quests(), quest, 1);
        const auto* cain = find_npc(snap, who::kCampCain);
        if (!asked_cain_ && free && cain && ticks <= kWalkTicks && std::ranges::any_of(items, [&](const Item& item) {
                const auto* info = d2d::rules::info_of(world.game_data->rules, item);
                return packed(item) && !item.identified && !item.camp_locked && !world.by_hand.has(item)
                    && info && info->kind == 2 && !info->two_handed && !item.ethereal;
            })) {
            const auto state = town.walker.to(world, commands, cain->x, cain->y, 2.f);
            if (state == Walker::State::walking) return true;
            if (state == Walker::State::arrived) {
                asked_cain_ = true;
                commands.emplace_back(cmd::Identify{});
                return true;
            }
        }
        weapon_checked_ = true;
        if (equip_upgrade(world, commands, true)) return true;
    }
    const Chore next = free_cells(world) < 4 ? Chore::room
        : weapon_failing(world) || unarmed(world) ? Chore::repair
        : snap.life < snap.max_life || snap.mana * 2 < snap.max_mana ? Chore::heal
        : drinks < 2 ? Chore::potions : !portal ? Chore::scroll : Chore::none;
    if (next != chore) {
        chore = next;
        town.wait_ticks = town.moves = 0;
        town.walker.reset();
    }
    const auto stop = [&](const char* message) { reason = message; return false; };
    const bool spare = chore == Chore::repair && unarmed(world) && !weapon_failing(world);
    const int merchant = chore == Chore::repair && !spare ? who::kCharsi : who::kAkara;
    if (snap.store_open && (snap.store_hc_idx != merchant || chore == Chore::none || chore == Chore::heal)) {
        commands.emplace_back(cmd::CloseTrade{});
        return true;
    }
    if (chore == Chore::none) return false;
    if (spare) {
        // A broken ethereal weapon cannot be mended. Keep it and try
        // the pack, including unidentified weapons, before refusing.
        if (!snap.store_open && equip_spare(world, commands)) return true;
        const auto unknown = std::ranges::find_if(items, [&](const Item& item) {
            const auto* info = d2d::rules::info_of(world.game_data->rules, item);
            return packed(item) && !item.identified && !item.camp_locked && info && info->kind == 2
                && (item.max_durability <= 0 || item.durability > 0);
        });
        if (unknown == items.end()) return stop("No working spare fits. Equip a repairable weapon.");
        for (const auto& item : items) {
            if (!packed(item) || item.camp_locked || world.by_hand.has(item)) continue;
            if (item.code == "isc" || (item.code == "ibk" && item.quantity > 0)) {
                if (snap.store_open) commands.emplace_back(cmd::CloseTrade{});
                else commands.emplace_back(cmd::IdentifyWith{ item.id, unknown->id });
                return true;
            }
        }
    }
    if (chore == Chore::room) {
        const auto stash = stash_spot(snap);
        for (const auto& item : items) {
            if (!stash || !packed(item) || item.row >= 4 || item.code == "box" || item.code == "tsc" || item.code == "tbk"
                || (healing(item) && drinks <= 2)
                || (!charm_half(world) && d2d::rules::is_charm(world.game_data->rules, item))) continue;   // it works where it is
            const auto [column, row] = room_in(world, panel::kStash, item);
            if (column < 0) continue;
            if (snap.store_open) commands.emplace_back(cmd::CloseTrade{});
            else if (walk_to(town, snap, decision, stash->first, stash->second)) {
                // One order batch so recall cannot strand gear on the cursor.
                commands.emplace_back(cmd::ToCursor{ item.id });
                commands.emplace_back(cmd::ToGrid{ panel::kStash, column, row });
            }
            return true;
        }
    }
    const auto spot = whereabouts(snap, merchant);
    if (!spot || town.wait_ticks > kWalkTicks) return stop("Could not reach the town vendor.");
    if (chore == Chore::heal) {
        visit_healer(town, snap, decision, *spot);
        return true;
    }
    if (!snap.store_open) {
        if (open_vendor(town, snap, decision, merchant, *spot, false) == Visit::missing)
            return stop("Could not find the town vendor.");
        return true;
    }
    if (++town.moves > 60) return stop("The vendor could not finish the trade.");
    if (chore == Chore::repair && !spare) {
        const int worn = mend_want(world, hero.store, wealth(snap));
        if (worn >= 0) { commands.emplace_back(cmd::Repair{ worn }); return true; }
    }
    if (chore == Chore::scroll || spare) {
        const int scroll = portal_purchase(snap, true, spare ? "isc" : "tsc");
        if (scroll >= 0) { commands.emplace_back(cmd::Buy{ scroll, false }); return true; }
    }
    if (chore == Chore::potions) {
        if (const auto* drink = potion_for(snap, true)) {
            for (const auto& tab : hero.store.tabs)
                for (const auto& good : tab)
                    if (good.id == drink->id && d2d::rules::item_price(snap.game_data->rules, good, hero.store.npc_id,
                            false, hero.store.header, hero.store.reduced) <= wealth(snap)) {
                        commands.emplace_back(cmd::Buy{ good.id, false });
                        return true;
                    }
        }
    }
    const int junk = bag_junk(world, true);
    if (junk >= 0) { commands.emplace_back(cmd::Sell{ junk }); return true; }
    if (chore == Chore::room) return stop("No room in the bag or personal stash.");
    if (spare) return stop("Not enough gold to identify a spare weapon.");
    return stop(chore == Chore::repair ? "Not enough gold to repair the weapon."
        : chore == Chore::potions ? "Not enough gold for healing potions." : "Not enough gold for a portal scroll.");
}

bool tick_town(TownMemory& town, const Snapshot& snap, Status& status, Decision& decision) {
    if (!town.in_visit) {
        reset_town(town);
        town.in_visit = true;
    }
    if (town.gear_gold < 0 && wealth(snap) * 2 / 5 > 0) {
        town.gear_gold = wealth(snap) * 2 / 5;
        town.gambles = 0;
    }
    if (own_corpse(town, snap, status, decision)) return false;
    if (!town.healed) {
        const bool hurt = life_percent(snap) < 95 || mana_percent(snap) < 70;
        const auto spot = whereabouts(snap, healer_npc(snap.act));
        if (hurt && spot && town.wait_ticks < kWalkTicks && town.heal_ticks < 75) {
            status.objective = "Healer";
            visit_healer(town, snap, decision, *spot);
            return false;
        }
        town.healed = true;
        town.wait_ticks = 0;
    }
    if (!snap.store_open && !(snap.world && snap.world->actor->held && !town.stashed && town.moves > 0) && tidy_bags(snap, decision)) return false;
    if (!town.shared && snap.world) { town.shared = true; share_gear(*snap.world); }
    // What's to be kept goes first: rare finds in the bags left no room for up to half of what the smiths had.
    if (!town.cleared && snap.world && !snap.store_open && town.vendor == 0 && !town.opened) {
        if ((snap.world->actor->held || bag_item(snap, ItemFate::stash) >= 0) && stashing(town, snap, status, decision)) return false;
        town.cleared = true;
        town.stashed = false;
        town.moves = town.wait_ticks = 0;
    }
    if (fetching(town, snap, status, decision)) return false;
    if (unstashing(town, snap, status, decision)) return false;
    if (shopping(town, snap, status, decision)) return false;
    if (socketing(town, snap, status, decision)) return false;
    if (hiring(town, snap, status, decision)) return false;
    if (party_hiring(town, snap, status, decision)) return false;
    if (respeccing(town, snap, status, decision)) return false;
    return !stashing(town, snap, status, decision);
}

}  // namespace d2d::autopilot
