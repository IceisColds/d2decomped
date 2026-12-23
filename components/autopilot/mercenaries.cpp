// SPDX-License-Identifier: GPL-3.0-or-later
#include "mercenaries.hpp"

#include "autopilot.hpp"
#include "gear.hpp"
#include "runewords.hpp"
#include "sharing.hpp"

#include <d2s_items.hpp>
#include <level.hpp>
#include <merc.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace d2d::autopilot {

namespace {

namespace cmd = d2d::game::cmd;
using d2d::game::World;

constexpr float kTalkReach = 5.f;              // cells from the hire NPC, as own_reward's

// The desert guards' auras, the most use to a party first. A unit holds one list per state (Fight::one_a_state), so
// a second guard with the same one adds only its spear: each follower takes one nobody's guard has yet. Holy Freeze
// slows everything in reach; Might is worth most to the followers, who mostly fight hand to hand; Prayer heals all.
// Thorns answers only what strikes hand to hand.
constexpr std::array<std::string_view, 6> kAuras{ "Holy Freeze", "Might", "Prayer", "Defiance", "Blessed Aim", "Thorns" };

int guard_aura(const World& world, int hire_id, int level) {
    for (std::size_t aura = 0; aura < kAuras.size(); ++aura)
        if (guard_with(world, hire_id, level, kAuras[aura])) return int(aura);
    return -1;
}

// What a hire adds to the party beside the others' mercenaries: 0 no guard, 1 an aura there already, more a new one.
int worth(const World& world, int hire_id, int level) {
    const int aura = guard_aura(world, hire_id, level);
    if (aura < 0) return guard_with(world, hire_id, level, {}) ? 1 : 0;
    const bool taken = std::ranges::any_of(world.players, [&](const auto& other) {
        const auto& header = other->character.header;
        return other.get() != world.actor && !other->companion.hired && header.merc_seed != 0
            && guard_aura(world, int(header.merc_type), merc_level(world, *other)) == aura;
    });
    // Holy Freeze is the leader's to hire (hiring), and a follower may pass the seller first.
    const auto& lead = world.lead();
    const bool leaders = aura == 0 && lead.autopiloted && !lead.companion.hired && outfitted_here(world, lead);
    return taken || leaders ? 1 : 1 + int(kAuras.size()) - aura;
}

// The gold left once what the potions and repairs of two trips and the gear's reserve (party_gear_want) take is put by.
std::int64_t gold_to_spare(const World& world) {
    const auto& stats = world.actor->character.stats;
    const auto level = stats.get(d2d::d2s::kLevel);
    return stats.get(d2d::d2s::kGold) + stats.get(d2d::d2s::kGoldBank) - level * level * 8 - 2 * trip_cost(stats);
}

}  // namespace

std::optional<d2d::game::Command> mercenary_deal(World& world) {
    const auto& hero = *world.actor;
    if (!hero.offline_follower || hero.held || hero.companion.hired || !d2d::game::in_town(world.level)) return {};
    // The party's gold: the mercenary with Insight first, for its mana, then only who has a weapon waiting.
    if (insight_first(world) || short_of_potions(world) || worn_down(world)) return {};
    const int act = world.act(), npc_class = hire_npc(act);
    const auto npc = std::ranges::find(world.level->npcs, npc_class, &d2d::game::Npc::hc_idx);
    if (npc == world.level->npcs.end()) return {};
    // Half of it stays: the next one's death isn't the end of the potions.
    const std::int64_t budget = gold_to_spare(world) / 2;
    if (budget <= 0) return {};
    const auto& header = hero.character.header;
    const bool hired = header.merc_seed != 0;
    const int own_level = hired ? merc_level(world, hero) : 0;
    // Act 2's guard in place of a rogue or another kind, unless that one wears a person's gifts.
    constexpr int kLevelsLost = 5;                 // at the most, for the aura (hiring)
    const bool swap = hired && act == 1 && outfitted_here(world, hero) && !guard_with(world, int(header.merc_type), own_level, {});
    // Act 2's guards only: the auras are theirs. Bare-handed one deals next to nothing, so its weapon is found first.
    if ((!hired && act == 1) || swap) {
        world.hire_list(act);
        int best = -1, best_worth = 0, best_level = 0;
        for (const auto& offer : world.hire_offers(act)) {
            if (offer.name == d2d::rules::kPaladinHireName || offer.cost > budget) continue;       // the companion is the player's to ask for
            if (!weapon_waits(world, offer.id, offer.exp)) continue;
            const int use = worth(world, offer.id, offer.level);
            if (use < best_worth || (use == best_worth && offer.level <= best_level) || (swap && (use < 2 || offer.level + kLevelsLost < own_level))) continue;
            best = offer.name;
            best_worth = use;
            best_level = offer.level;
        }
        if (best >= 0) return cmd::Hire{ best };
    }
    // One far under its hero falls again in minutes: a rogue of Normal's, back 38 times in one game's Nightmare, took
    // the gold for potions.
    constexpr int kLevelsBehind = 10;
    const bool keeps_up = own_level + kLevelsBehind >= hero.character.stats.get(d2d::d2s::kLevel);
    const bool armed = std::ranges::contains(hero.character.merc_items, int(d2d::d2s::body_location::kRightArm), &d2d::d2s::Item::slot)
        || (hired && weapon_waits(world, int(header.merc_type), header.merc_exp));
    if (hired && header.merc_dead && keeps_up && armed && d2d::rules::merc_resurrect_cost(own_level) <= budget) return cmd::ResurrectMerc{ int(npc - world.level->npcs.begin()) };
    return {};
}

std::optional<d2d::game::Command> own_mercenary(World& world) {
    if (!d2d::game::in_town(world.level)) return {};
    const auto& npcs = world.level->npcs;
    const auto npc = std::size_t(std::ranges::find(npcs, hire_npc(world.act()), &d2d::game::Npc::hc_idx) - npcs.begin());
    if (npc >= npcs.size() || npc >= world.npc_states.size() || world.npc_states[npc].hidden) return {};
    const auto& state = world.npc_states[npc];
    const auto& player = world.actor->player;
    if (std::hypot(float(state.x) - float(player.x), float(state.y) - float(player.y)) > kTalkReach) return {};
    return mercenary_deal(world);
}

bool party_wants_mercenary(World& world) {
    auto& before = *world.actor;
    const bool found = std::ranges::any_of(world.players, [&](const auto& member) {
        if (!member->offline_follower || !world.here(*member) || member->ghost || member->body) return false;
        world.act_as(*member);
        return mercenary_deal(world).has_value();
    });
    world.act_as(before);
    return found;
}

}  // namespace d2d::autopilot
