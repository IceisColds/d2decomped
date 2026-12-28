// SPDX-License-Identifier: GPL-3.0-or-later
// The offline party's runewords: which hero is due which, the runes kept for them, the bases to
// look for, and the making. docs/autopilot.md.
#pragma once

#include <world.hpp>

#include <d2s_items.hpp>

#include <cstdint>
#include <string_view>
#include <vector>

namespace d2d::autopilot {

// Whether the party still wants a rune of this code for a runeword it plans, spares aside.
[[nodiscard]] bool rune_kept(const d2d::game::World& world, std::string_view code);
// How many runes of this code the party holds over what its runewords want; under 0, how many it's short.
[[nodiscard]] int rune_spare(const d2d::game::World& world, std::string_view code);
// Whether it's a lone Barbarian's weapon for Honor, waiting for its sockets or runes: not one to wear plain meanwhile.
[[nodiscard]] bool waits_for_honor(const d2d::game::World& world, const d2d::d2s::Item& item);
// Whether it's a polearm for the leader's Insight, or a weapon for Larzuk to make Honor's, which full bags make room for.
[[nodiscard]] bool polearm_wanted(const d2d::game::World& world, const d2d::d2s::Item& item);
// Whether `item` is an empty base for a runeword the acting hero is due and could wear, and it has none for it yet.
[[nodiscard]] bool base_wanted(const d2d::game::World& world, const d2d::d2s::Item& item);
// Whether `item` is an elite base people look for, better than any of its kind the leader keeps: an ethereal polearm or
// one of four sockets, a light body armor (Archon Plate), a Monarch or a Paladin's shield, a Phase Blade or Berserker Axe.
[[nodiscard]] bool prize_base(const d2d::game::World& world, const d2d::d2s::Item& item);
// How many Tal and Eth runes the party lacks to give everyone due one a Stealth.
[[nodiscard]] int stealth_runes_short(const d2d::game::World& world);
// Whether the leader's guard holds Insight, or the leader has it, or a polearm for it, for him to hold.
[[nodiscard]] bool guard_for_insight(const d2d::game::World& world);
// Whether the leader has a polearm for Insight, or Insight itself, and no guard to hold it.
[[nodiscard]] bool polearm_lacks_guard(const d2d::game::World& world);
// Whether the leader has its Insight's polearm ready, a guard to hold it, and some of its runes missing.
[[nodiscard]] bool insight_runes_short(const d2d::game::World& world);
// Whether one of those is a low one, Ral, Tir or Tal: Normal's Countess has them far more often than Nightmare's.
[[nodiscard]] bool insight_low_runes_short(const d2d::game::World& world);
// How many of Honor's runes a lone Barbarian with a weapon of five sockets ready for it lacks: the low ones (El, Ith,
// Tir), which Normal's Countess has, or the others (Amn, Sol), Nightmare's.
[[nodiscard]] int honor_runes_short(const d2d::game::World& world, bool low);
// Whether someone due Ancients' Pledge has its Ort, but not a Ral or a Tal besides the ones kept for Insight.
[[nodiscard]] bool pledge_low_runes_short(const d2d::game::World& world);
// Whether, from Nightmare on, that polearm waits for a Sol: lesser runes are cubed up to one.
[[nodiscard]] bool sol_sought(const d2d::game::World& world);
// Whether Larzuk still owes the leader sockets in this difficulty (0..2), and its Insight has no polearm yet, or a lone
// Barbarian's Honor no weapon.
[[nodiscard]] bool sockets_waiting(const d2d::game::World& world, int difficulty);
// Whether someone has the runes for a shield's runeword, Ancients' Pledge or Rhyme, strength for a plain shield, and none.
[[nodiscard]] bool shield_base_short(const d2d::game::World& world);
// The best in the leader's bags for that, -1 none.
[[nodiscard]] int socketing_base(const d2d::game::World& world);
// Such a base in the open shop for `budget` gold at most, -1 none: once the party holds the hero's runes for it, or
// ahead of them while it's cheap (vendors have none from character level 20 but in Normal's Acts 1 and 2).
[[nodiscard]] int base_purchase(const d2d::game::World& world, const d2d::rules::Store& store, std::int64_t budget);
// The strongest spear or polearm in the open shop for the acting hero's guard, for `budget` gold at most, -1 none.
[[nodiscard]] int guard_purchase(const d2d::game::World& world, const d2d::rules::Store& store, std::int64_t budget);
// The armour or helm in the open shop that protects the acting hero's mercenary best, for `budget` gold at most, -1 none.
[[nodiscard]] int guard_armour_purchase(const d2d::game::World& world, const d2d::rules::Store& store, std::int64_t budget);
// In town: the runes for the acting hero's base brought over from the party, and the orders that set them.
[[nodiscard]] std::vector<d2d::game::Command> make_word(d2d::game::World& world);
// Whether `item` is for a mercenary: the leader's finished runeword for its own, or a helm that steals more life than
// the leader's or, a follower's find, a follower's.
[[nodiscard]] bool for_mercenary(const d2d::game::World& world, const d2d::d2s::Item& item);
// The orders that hand the acting hero's mercenary what's for it, a follower's find brought over first in town.
[[nodiscard]] std::vector<d2d::game::Command> arm_mercenary(d2d::game::World& world);
// Whether the hero's mercenary could wear the item now.
[[nodiscard]] bool mercenary_takes(const d2d::game::World& world, const d2d::game::World::Player& hero, const d2d::d2s::Item& item);
// The level of the hero's mercenary, dead or alive, by its experience.
[[nodiscard]] int merc_level(const d2d::game::World& world, const d2d::game::World::Player& hero);
// Whether the hero's mercenary wears nothing but what arm_mercenary and use_cube give.
[[nodiscard]] bool outfitted_here(const d2d::game::World& world, const d2d::game::World::Player& hero);
// Whether the hero's mercenary, dead or alive, has Insight in hand: its Meditation is mana for the whole party.
[[nodiscard]] bool holds_insight(const d2d::game::World& world, const d2d::game::World::Player& hero);
// Whether the followers' own mercenaries wait: Insight can be made, and a leader the autopilot plays has it on none.
[[nodiscard]] bool insight_first(const d2d::game::World& world);
// Whether the acting follower carries a weapon worth having for a guard of this hire id and experience.
[[nodiscard]] bool weapon_waits(const d2d::game::World& world, int hire_id, std::uint32_t experience);
// Whether a hire id is a desert guard, with this aura or (empty) any.
[[nodiscard]] bool guard_with(const d2d::game::World& world, int hire_id, int level, std::string_view aura);

}  // namespace d2d::autopilot
