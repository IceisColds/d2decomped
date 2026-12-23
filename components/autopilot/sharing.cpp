// SPDX-License-Identifier: GPL-3.0-or-later
#include "sharing.hpp"

#include "autopilot.hpp"
#include "gear.hpp"

#include <d2s_items.hpp>
#include <level.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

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

namespace {

// What a trip to town for potions costs.
std::int64_t trip_cost(const d2d::d2s::Stats& purse) { return 600 + purse.get(d2d::d2s::kLevel) * 60; }

}  // namespace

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

}  // namespace d2d::autopilot
