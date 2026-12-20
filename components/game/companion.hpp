// SPDX-License-Identifier: GPL-3.0-or-later
// World-side Paladin companion: spawn, follow, pickup, combat, sidecar save.
#pragma once

#include "world.hpp"

namespace d2d::game {

// Dummy NPC look used when the companion is drawn as a player composite.
const Npc& companion_npc();

void companion_load(World& world);
void companion_store(World& world);
void companion_spawn(World& world);
void companion_turn(World& world, std::uint32_t now_ms);
bool companion_hire(World& world);
bool companion_resurrect(World& world, int npc);
bool companion_merc_item(World& world, int slot);
bool companion_command(World& world, const Command& command);

}  // namespace d2d::game
