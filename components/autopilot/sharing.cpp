// SPDX-License-Identifier: GPL-3.0-or-later
#include "sharing.hpp"

#include "autopilot.hpp"
#include "charms.hpp"
#include "evaluation.hpp"
#include "gear.hpp"
#include "runewords.hpp"
#include "surplus.hpp"

#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <item_price.hpp>
#include <level.hpp>
#include <wear.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

namespace d2d::autopilot {

bool share_potion(d2d::game::World& world, bool from_leader) {
    using namespace d2d::d2s;
    using Player = d2d::game::World::Player;
    auto& receiver = *world.actor;
    const auto available = [&](const Player& hero) {
        return (hero.offline_follower || (from_leader && &hero == &world.lead())) && world.here(hero) && !hero.ghost && !hero.body && !hero.held
            && hero.raising < 0 && hero.character.stats.fixed(kLife) > 0;
    };
    if (d2d::game::in_town(world.level) || !available(receiver)) return false;

    // Count the belt towards the reserve, but never disturb a queued belt drink.
    const auto bag = [](const Item& item) { return item.location == item_location::kStored && item.panel == item_panel::kInventory; };
    for (const bool healing : { true, false }) {
        if (!healing && !casts_spells(world)) break;
        const auto wanted = [healing](const Item& item) {
            return !is_rejuv(item.code) && (healing ? is_healing(item.code) : is_mana(item.code));
        };
        const auto carried = [&](const Item& item) { return (bag(item) || item.location == item_location::kBelt) && wanted(item); };
        auto& mine = receiver.character.items;
        if (std::ranges::count_if(mine, carried) > 1) continue;
        for (const auto& donor : world.players) {
            if (donor.get() == &receiver || !available(*donor) || (from_leader && donor.get() != &world.lead())
                || std::hypot(donor->player.x - receiver.player.x, donor->player.y - receiver.player.y) > 2.f) continue;
            auto& items = donor->character.items;
            const auto spare = std::ranges::find_if(items, [&](const Item& item) { return bag(item) && wanted(item); });
            if (spare == items.end()) continue;
            world.act_as(*donor);
            const int reserve = (potions_wanted(world, healing) + 1) / 2;
            world.act_as(receiver);
            if (std::ranges::count_if(items, carried) <= reserve) continue;
            const auto [column, row] = room_in(world, item_panel::kInventory, *spare);
            if (column < 0) return false;
            auto& gift = mine.emplace_back(std::move(*spare));
            items.erase(spare);
            gift.column = column;
            gift.row = row;
            return true;
        }
    }
    return false;
}

using Hero = d2d::game::World::Player;

bool shares_gear(const d2d::game::World& world, const Hero& hero) {
    return (hero.offline_follower || (&hero == &world.lead() && hero.autopiloted)) && world.here(hero) && !hero.ghost && !hero.body && !hero.held;
}

bool loose_gear(const d2d::game::World& world, const d2d::d2s::Item& item) {
    using namespace d2d::d2s;
    if (item.location != item_location::kStored || (item.panel != item_panel::kInventory && item.panel != item_panel::kStash)) return false;
    const auto& tables = world.game_data->rules;
    const auto* info = d2d::rules::info_of(tables, item);
    return info && item.identified && item.quality >= 4 && !item.runeword
        && (info->kind != 0 || d2d::rules::type_is(tables, info->type, "ring") || d2d::rules::type_is(tables, info->type, "amul"));
}

namespace {

// Whom but `owner` it improves most, nullptr nobody.
Hero* heir_to(d2d::game::World& world, const Hero& owner, const d2d::d2s::Item& item) {
    auto& before = *world.actor;
    Hero* best = nullptr;
    float best_gain = 0.f;
    for (const auto& hero : world.players) {
        if (hero.get() == &owner || !shares_gear(world, *hero)) continue;
        world.act_as(*hero);
        if (const float gain = wear_gain(world, item); gain > best_gain) { best_gain = gain; best = hero.get(); }
    }
    world.act_as(before);
    return best;
}

// Whose charm half has a place for a charm its finder has none for, whoever it does most for.
Hero* charm_heir(d2d::game::World& world, const Hero& owner, const d2d::d2s::Item& item) {
    auto& before = *world.actor;
    Hero* best = nullptr;
    float most = 0.f;
    for (const auto& hero : world.players) {
        if (hero.get() == &owner || !shares_gear(world, *hero)) continue;
        world.act_as(*hero);
        if (!charm_carried(world, item)) continue;
        if (const float worth = gear_score(world, item); worth > most) { most = worth; best = hero.get(); }
    }
    world.act_as(before);
    return best;
}

}  // namespace

// A follower's graded spare, while the leader has a place for it.
static bool graded_for_stash(d2d::game::World& world, const d2d::d2s::Item& item) {
    // Let the leader's fate check include future upgrades, even below the trade cutoff.
    if (!spare_ring_fate(item) && !grade_of(world.game_data->rules, item)) return false;
    auto& before = *world.actor;
    world.act_as(world.lead());
    const bool kept = fate_of(world, item) == ItemFate::stash;
    world.act_as(before);
    return kept;
}

// d2d's own: each hero judged its finds for itself, so a rare axe a Sorceress found was sold, or lay in her stash.
bool share_gear(d2d::game::World& world) {
    if (!d2d::game::in_town(world.level) || !shares_gear(world, world.lead())) return false;
    auto& before = *world.actor;
    bool given = false;
    for (const auto& owner : world.players) {
        if (!shares_gear(world, *owner)) continue;
        world.act_as(*owner);
        std::vector<int> spare;
        for (const auto& item : owner->character.items)
            if (owner.get() != &world.lead() && prize_base(world, item)) spare.push_back(item.id);
            else if (loose_charm(world, item)) { if (!charm_carried(world, item)) spare.push_back(item.id); }
            else if (loose_gear(world, item))
                if (const auto fate = fate_of(world, item); fate == ItemFate::sell || fate == ItemFate::stash || (fate == ItemFate::keep && owner.get() != &world.lead() && world.by_hand.has(item))) spare.push_back(item.id);
        for (const int id : spare) {
            auto& items = owner->character.items;
            const auto item = std::ranges::find(items, id, &d2d::d2s::Item::id);
            auto* heir = item == items.end() ? nullptr : prize_base(world, *item) ? &world.lead()
                : loose_charm(world, *item) ? charm_heir(world, *owner, *item) : heir_to(world, *owner, *item);
            // A follower has no stash: what nobody wears goes by the leader's bags into the shared one.
            if (!heir && item != items.end() && owner.get() != &world.lead() && (world.by_hand.has(*item) || (shares_out(world) && keepsake(*item)) || graded_for_stash(world, *item))) heir = &world.lead();
            if (!heir) continue;
            world.act_as(*heir);
            const auto [column, row] = room_in(world, d2d::d2s::item_panel::kInventory, *item);
            if (column < 0) continue;
            auto& gift = heir->character.items.emplace_back(std::move(*item));
            items.erase(item);
            gift.panel = d2d::d2s::item_panel::kInventory;
            gift.column = column;
            gift.row = row;
            given = true;
        }
    }
    world.act_as(before);
    return given;
}

// d2d's own: rares went into the stash and never out. Full from Act 5 on, it left the bags full of runes and bases, so
// that no rare fit there on its way to a shop either. The first that fits there, a base nobody wants among them.
int stash_junk(d2d::game::World& world) {
    auto& lead = world.lead();
    if (!leads_party(world)) return -1;
    auto& before = *world.actor;
    world.act_as(lead);
    const auto level = lead.character.stats.get(d2d::d2s::kLevel);
    const auto junk = std::ranges::find_if(lead.character.items, [&](const d2d::d2s::Item& item) {
        if (item.panel != d2d::d2s::item_panel::kStash || !item.socketed_items.empty() || fate_of(world, item) != ItemFate::sell) return false;
        const auto* info = d2d::rules::info_of(world.game_data->rules, item);
        const bool spare = info && !item.runeword && info->kind != 0 && item.quality <= 3;
        const bool outgrown = (item.quality == 4 || item.quality == 6) && loose_gear(world, item)
            && d2d::game::required_level(*world.game_data, item, lead.character.character_class) <= level;
        return (spare || (outgrown && !heir_to(world, lead, item))) && room_in(world, d2d::d2s::item_panel::kInventory, item).first >= 0;
    });
    world.act_as(before);
    return junk == lead.character.items.end() ? -1 : junk->id;
}

std::int64_t trip_cost(const d2d::d2s::Stats& purse) { return 600 + purse.get(d2d::d2s::kLevel) * 60; }

bool share_gold(d2d::game::World& world) {
    using namespace d2d::d2s;
    auto& before = *world.actor;
    auto& purse = world.lead().character.stats;
    const std::int64_t trip = trip_cost(purse);
    const bool town = d2d::game::in_town(world.level);
    const std::int64_t bank = town ? purse.get(kGoldBank) : 0;      // the stash is only there
    for (const auto& member : world.players) {
        if (!member->offline_follower || member->ghost || member->body || !world.here(*member)) continue;
        auto& theirs = member->character.stats;
        const std::int64_t lent = trip - theirs.get(kGold) - theirs.get(kGoldBank);
        if (lent * 2 <= trip || purse.get(kGold) + bank < trip + lent) continue;
        world.act_as(*member);
        const bool dry = short_of_potions(world) || (town && worn_down(world));
        world.act_as(before);
        if (!dry) continue;
        const std::int64_t banked = std::min(bank, lent);
        purse.values[kGoldBank] -= banked;
        purse.values[kGold] -= lent - banked;
        theirs.values[kGold] += lent;
        return true;
    }
    return false;
}

namespace {

std::int64_t spare_of(const d2d::game::World& world, const Hero& hero) {
    const auto& purse = hero.character.stats;
    if (!hero.offline_follower || !world.here(hero) || hero.ghost || hero.body) return 0;
    return std::max<std::int64_t>(purse.get(d2d::d2s::kGold) + purse.get(d2d::d2s::kGoldBank) - trip_cost(purse), 0);
}

}  // namespace

std::int64_t party_spare(const d2d::game::World& world) {
    std::int64_t together = 0;
    for (const auto& hero : world.players) together += spare_of(world, *hero);
    return together;
}

bool pool_gold(d2d::game::World& world, std::int64_t wanted) {
    using namespace d2d::d2s;
    auto& lead = world.lead().character.stats;
    std::int64_t missing = wanted - lead.get(kGold) - lead.get(kGoldBank);
    if (missing <= 0) return true;
    if (!d2d::game::in_town(world.level) || party_spare(world) < missing) return false;
    while (missing > 0) {
        const auto richest = std::ranges::max_element(world.players, {}, [&](const auto& hero) { return spare_of(world, *hero); });
        const std::int64_t part = std::min(spare_of(world, **richest), missing);
        auto& theirs = (*richest)->character.stats.values;
        const std::int64_t banked = std::min<std::int64_t>(theirs[kGoldBank], part);
        theirs[kGoldBank] -= banked;
        theirs[kGold] -= part - banked;
        lead.values[kGoldBank] += part;
        missing -= part;
    }
    return true;
}

// A death drops the whole purse where it happened (FUN_005359f0), and the whole party's leaves it behind for a new
// game: one lost 28,000 gold at the start of Act 4, had none for potions and died there 160 times. What's stashed
// stays, and shops and smiths take it from there. The leader keeps a second trip's worth to lend.
std::int64_t spare_gold(const d2d::game::World& world) {
    using namespace d2d::d2s;
    constexpr std::int64_t kStashGoldMax = 2500000, kWorthIt = 500;
    const auto& purse = world.actor->character.stats;
    const std::int64_t spare = purse.get(kGold) - trip_cost(purse) * (world.actor->offline_follower ? 1 : 2);
    return spare >= kWorthIt && purse.get(kGoldBank) < kStashGoldMax ? spare : 0;
}

bool party_spare_gold(d2d::game::World& world) {
    auto& before = *world.actor;
    const bool found = std::ranges::any_of(world.players, [&](const auto& member) {
        if (!world.here(*member) || member->ghost || member->body || (member.get() != &world.lead() && !member->offline_follower)) return false;
        world.act_as(*member);
        return spare_gold(world) > 0;
    });
    world.act_as(before);
    return found;
}

std::int64_t gold_each(const d2d::game::World& world) {
    std::int64_t sum = 0;
    for (const auto& member : world.players) sum += member->character.stats.get(d2d::d2s::kGold) + member->character.stats.get(d2d::d2s::kGoldBank);
    return sum / std::max<std::int64_t>(std::ssize(world.players), 1);
}

namespace {

// What the hero lacks of half its healing potions, and with `mana` of half its mana potions, at a twelfth of a trip
// each: 225 to 250 gold in Nightmare's Acts 1 and 2 at level 42.
std::int64_t supplies_of(d2d::game::World& world, Hero& hero, bool mana) {
    auto& before = *world.actor;
    world.act_as(hero);
    std::int64_t missing = 0;
    for (const bool healing : { true, false }) {
        if (!healing && (!mana || !casts_spells(world))) break;
        const auto had = std::ranges::count_if(hero.character.items, [&](const d2d::d2s::Item& item) {
            return item.panel != d2d::d2s::item_panel::kStash && (healing ? is_healing(item.code) : is_mana(item.code)); });
        missing += std::max<std::int64_t>((potions_needed(world, healing) + 1) / 2 - had, 0);
    }
    const auto cost = missing * trip_cost(hero.character.stats) / 12;
    world.act_as(before);
    return cost;
}

std::int64_t gold_of(const Hero& hero) { return hero.character.stats.get(d2d::d2s::kGold) + hero.character.stats.get(d2d::d2s::kGoldBank); }

}  // namespace

std::int64_t supplies_cost(d2d::game::World& world) {
    std::int64_t sum = 0;
    for (const auto& member : world.players) sum += supplies_of(world, *member, member.get() == &world.lead());
    return sum;
}

// d2d's own: one follower two potions short kept the party earning gold for 9,000 ticks beside a leader who bought ten
// of mana. Each keeps what its own cost; the last coin a shop doesn't take is 60 (potion_purchase).
bool share_supplies(d2d::game::World& world) {
    constexpr std::int64_t kLeft = 60;
    auto& lead = world.lead();
    if (!d2d::game::in_town(world.level) || !lead.autopiloted) return false;
    const auto shares = [&](const Hero& hero) { return (hero.offline_follower || &hero == &lead) && world.here(hero) && !hero.ghost && !hero.body; };
    for (const auto& member : world.players) {
        if (!member->offline_follower || !shares(*member)) continue;
        const std::int64_t needs = supplies_of(world, *member, false);
        const std::int64_t lack = needs + kLeft - gold_of(*member);
        if (needs == 0 || lack <= 0) continue;
        Hero* giver = nullptr;
        std::int64_t most = 0;
        for (const auto& other : world.players) {
            if (other == member || !shares(*other)) continue;
            if (const auto spare = gold_of(*other) - supplies_of(world, *other, other.get() == &lead) - kLeft; spare > most) { most = spare; giver = other.get(); }
        }
        const std::int64_t part = std::min(lack, most);
        if (!giver || gold_of(*member) + part < trip_cost(member->character.stats) / 12 + kLeft) continue;       // not one potion's worth
        auto& theirs = giver->character.stats.values;
        const std::int64_t banked = std::min<std::int64_t>(theirs[d2d::d2s::kGoldBank], part);
        theirs[d2d::d2s::kGoldBank] -= banked;
        theirs[d2d::d2s::kGold] -= part - banked;
        member->character.stats.values[d2d::d2s::kGold] += part;
        return true;
    }
    return false;
}

std::int64_t loot_worth(d2d::game::World& world) {
    auto& before = *world.actor;
    std::int64_t sum = 0;
    for (const auto& member : world.players) {
        world.act_as(*member);
        for (const auto& item : member->character.items)
            if (item.location == d2d::d2s::item_location::kStored && item.panel == d2d::d2s::item_panel::kInventory && fate_of(world, item) == ItemFate::sell)
                sum += d2d::rules::item_price(world.game_data->rules, item, "akara", true, member->character.header);       // any vendor: they differ by little
    }
    world.act_as(before);
    return sum;
}

}  // namespace d2d::autopilot
