// SPDX-License-Identifier: GPL-3.0-or-later
// World-side Paladin companion (docs/companions.md): hire, spawn, gear,
// pickup, revive, sidecar save. His fighting is the hireling's turn
// (fight/companion.cpp).
#pragma once

#include "world.hpp"

#include <string>

namespace d2d::game {

// The acting player's sidecar as they enter. A LAN joiner's save is on their own machine: none.
void companion_load(World& world);
// Writes it: "" when done or there's none to write, else why not.
[[nodiscard]] std::string companion_store(World& world);
// How he's drawn and moves, bare: a Paladin with the Act 2 guard's MonStats row.
[[nodiscard]] Npc companion_look(const GameData& game_data);
// Puts him beside the player; with the life he was saved with (`from_save`), or full.
void companion_spawn(World& world, bool from_save);
// Every player's: the ground items near him.
void companion_turn(World& world, std::uint32_t now_ms);
// Whether the acting player may hire him here.
[[nodiscard]] bool companion_for_hire(const World& world);
bool companion_hire(World& world);
[[nodiscard]] d2d::rules::Trade companion_resurrect(World& world);
// The Hireling screen's click: `slot` 1..10 a body place, 0 anywhere on him.
void companion_merc_item(World& world, int slot, std::uint32_t now_ms);
bool companion_command(World& world, const Command& command, std::uint32_t now_ms);
// He with what he wears and carries, as the sidecar and the View have him.
[[nodiscard]] d2d::rules::Companion companion_whole(const Fight::Hero& hero);

}  // namespace d2d::game
