// SPDX-License-Identifier: GPL-3.0-or-later
// What an item is worth to this character: what to wear, pick up, keep,
// sell and put runes in.
#pragma once

#include "types.hpp"

#include <world.hpp>

#include <d2s_items.hpp>

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace d2d::autopilot {

// A caster lives off its spells: its weapon's damage counts for little.
[[nodiscard]] bool casts_spells(const d2d::game::World& world);
[[nodiscard]] bool sings(const d2d::game::World& world, const d2d::game::World::Player& hero);
[[nodiscard]] bool casts_spells(const d2d::game::World& world, const d2d::game::World::Player& hero);
// Whether an Assassin lays traps, which go down at the attack's speed: hers is attack speed, not faster cast.
[[nodiscard]] bool lays_traps(const d2d::game::World& world, const d2d::game::World::Player& hero);
// Whether the hero throws Lightning Fury: an Amazon with a point in it. She fights with a stack of javelins, keeps the
// last kJavelinsKept to strike with, and carries a second stack.
[[nodiscard]] bool throws_javelins(const d2d::game::World& world, const d2d::game::World::Player& hero);
// Whether the hero is a Barbarian who strikes with a weapon in each hand.
[[nodiscard]] bool swings_both(const d2d::game::World& world, const d2d::game::World::Player& hero);
// Whether he holds a weapon in each hand: that, or a Barbarian alone who kills with War Cry.
[[nodiscard]] bool fills_both(const d2d::game::World& world, const d2d::game::World::Player& hero);
inline constexpr int kJavelinsKept = 8;
// A second stack from the open shop for one who throws them and carries none, by its id, -1 none.
[[nodiscard]] int javelin_purchase(const d2d::game::World& world, const d2d::rules::Store& store, std::int64_t budget);
// Potions strewn over every column leave no room for a stack of javelins this shop has: one moved out of the column
// quickest cleared, nothing when there's room or it can't be made.
[[nodiscard]] std::vector<d2d::game::Command> room_for_javelins(const d2d::game::World& world, const d2d::rules::Store& store);
// Whether a hero of the party who throws them lacks a second stack and can pay for one.
[[nodiscard]] bool party_lacks_javelins(d2d::game::World& world);
// How many healing and mana potions a hero needs: a spell build lives on mana.
[[nodiscard]] int potions_needed(const d2d::game::World& world, bool healing);
// How many to carry: a few more for a hero alone.
[[nodiscard]] int potions_wanted(const d2d::game::World& world, bool healing);
// Early runners keep a small supply in their belt or backpack.
[[nodiscard]] int stamina_needed(const d2d::game::World& world);
[[nodiscard]] int stamina_purchase(const d2d::game::World& world, const d2d::rules::Store& store);
// A follower's healing or mana potion from the leader's open shop while it carries too few, -1 none.
[[nodiscard]] int potion_purchase(const d2d::game::World& world, const d2d::rules::Store& store);
// Whether the actor has under half the healing or (a caster) mana potions it needs.
[[nodiscard]] bool short_of_potions(const d2d::game::World& world);
// The acting follower to town and back alone, paying for a portal scroll and the potions it lacks
// (World::step_out). False: not from here, not now or not with this purse, and nothing's paid.
bool supply_run(d2d::game::World& world);
// Whether the acting hero has nothing left to heal with.
[[nodiscard]] bool out_of_potions(const d2d::game::World& world);
// What the acting hero wears most in need of the open smith's hammer, for `budget` gold at the most:
// its weapon first, then the worst; by its id, -1 nothing.
[[nodiscard]] int mend_want(const d2d::game::World& world, const d2d::rules::Store& store, std::int64_t budget);
// Whether something the acting hero wears is down to half its durability or less, or half its javelins.
[[nodiscard]] bool worn_down(const d2d::game::World& world);
// Whether its weapon has a fifth of its durability left or less, or no javelins to throw and none in the bags.
[[nodiscard]] bool weapon_failing(const d2d::game::World& world);
// The acting hero has no weapon in hand, or only a broken one.
[[nodiscard]] bool unarmed(const d2d::game::World& world);
// It has too little gold for potions and a smith both.
[[nodiscard]] bool penniless(const d2d::game::World& world);
// The leader has a scroll or a charge of Town Portal.
[[nodiscard]] bool has_portal(const d2d::game::World& world);
// A set's or a unique, never sold: an ethereal Titan's Revenge or Sandstorm Trek mends itself.
[[nodiscard]] bool keepsake(const d2d::d2s::Item& item);
// The weapon in the hand of one who throws javelins and has them in the bags: a spear leaves no room there to be
// swapped for them, so it's sold where it is. By its id, -1 none.
[[nodiscard]] int spear_to_sell(const d2d::game::World& world);
// Something in the acting hero's bags to sell, by its id, -1 nothing.
[[nodiscard]] int bag_junk(const d2d::game::World& world, bool trip = false);
// Whether a hero of the party, the leader too, has under half the healing or (a caster) mana potions it needs.
[[nodiscard]] bool party_short_of_potions(d2d::game::World& world);
// Whether a follower within `reach` cells of the leader still has something to buy from the leader's open shop.
[[nodiscard]] bool follower_buying(d2d::game::World& world, float reach);
// Whether a hero of the party has none of the boss potion this vendor is asked for, and could buy it.
[[nodiscard]] bool party_lacks_ward(d2d::game::World& world, int npc);
void drink_stamina(const Snapshot& snap, Decision& decision);
// An Antidote Potion for Andariel or a Thawing Potion for Duriel from the open shop, once the way to
// that boss is open and the acting hero carries under two: by its id, -1 none.
[[nodiscard]] int ward_purchase(const d2d::game::World& world, const d2d::rules::Store& store);
// Drinks one by that boss while none is working, and what's left once it's dead.
void drink_ward(const Snapshot& snap, Decision& decision);
// Points for `item` worn by the acting hero, or by `hero`, requirements aside.
// Whether the class makes most of a party's kills: a boss's in seconds, not a Barbarian's shouts or a Necromancer's pets.
[[nodiscard]] bool makes_kills(int character_class);
[[nodiscard]] float advisory_property(const d2d::game::World& world, const d2d::game::World::Player& hero, const d2d::d2s::ItemProp& prop);
[[nodiscard]] float gear_score(const d2d::game::World& world, const d2d::d2s::Item& item);
[[nodiscard]] float gear_score(const d2d::game::World& world, const d2d::game::World::Player& hero, const d2d::d2s::Item& item);
// Try a working weapon already in the pack, keeping any displaced gear.
[[nodiscard]] bool equip_spare(const d2d::game::World& world, std::vector<d2d::game::Command>& commands);
// Queue the best wearable bag upgrade, including storage for anything displaced.
[[nodiscard]] bool equip_upgrade(const d2d::game::World& world, std::vector<d2d::game::Command>& commands, bool trip_weapon = false);
// Whether `item` would be put on in place of what's worn now.
[[nodiscard]] bool improves(const d2d::game::World& world, const d2d::d2s::Item& item);
// How much, in points: 0 where it wouldn't.
[[nodiscard]] float wear_gain(const d2d::game::World& world, const d2d::d2s::Item& item);
// A step towards room in the leader's full bags for `wanted`, onto `commands`; false when nothing may go. With what a
// vendor gives for it, `sale`, spare potions go too, but nothing worth more than that.
bool make_way(const d2d::game::World& world, const d2d::d2s::Item& wanted, std::vector<d2d::game::Command>& commands, int sale = 0);
// What a vendor gives for something a hero alone lays spare potions down for; 0 when it isn't worth that.
[[nodiscard]] int dear_loot(const d2d::game::World& world, const d2d::d2s::Item& item);
// What to do with an item in the bags.
// Whether the autopilot leads an offline party.
[[nodiscard]] bool leads_party(const d2d::game::World& world);
[[nodiscard]] ItemFate fate_of(const d2d::game::World& world, const d2d::d2s::Item& item);
// Whether an item on the floor is worth the walk and the room.
[[nodiscard]] bool worth_picking(const d2d::game::World& world, const d2d::d2s::Item& item);

// A free place for `item` in one of the player's grids, {-1, -1} none.
[[nodiscard]] std::pair<int, int> room_in(const d2d::game::World& world, int panel, const d2d::d2s::Item& item);
// Lays down what the leader holds where nothing's free: a person's gear changes places with something in the bags that
// may go instead. False when nothing may.
bool lay_down(const d2d::game::World& world, std::vector<d2d::game::Command>& commands);
// A part of the Horadric Staff or Khalim's Will from the leader's bags into the Cube. Whether one went.
bool stow_part(const d2d::game::World& world, std::vector<d2d::game::Command>& commands);
// The healing and mana potions to sell so that `item` fits the bags: none when it does already, nullopt when they can't.
[[nodiscard]] std::optional<std::vector<int>> potions_in_way(const d2d::game::World& world, const d2d::d2s::Item& item);
// Buys `good` from the open store, the potions in its way sold first. True when any were.
bool buy_with_room(const d2d::game::World& world, const d2d::rules::Store& store, int good, std::vector<d2d::game::Command>& commands);
// Inventory cells nothing's in.
[[nodiscard]] int free_cells(const d2d::game::World& world);

// Runes and a base that make a runeword better than what's worn.
struct RunewordPlan { int base = -1; std::vector<int> runes; };
[[nodiscard]] RunewordPlan runeword_plan(const d2d::game::World& world);

}  // namespace d2d::autopilot
