// SPDX-License-Identifier: GPL-3.0-or-later
// A Paladin hireling companion: hire, gear, backpack, skill tree, sidecar
// persistence. Kept apart from the 1:1 hireling rules (hire.hpp, merc.hpp).
#pragma once

#include "rules.hpp"

#include <d2s.hpp>
#include <d2s_items.hpp>
#include <hire.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace d2d::rules {

inline constexpr int kPaladinClass = 3;                 // d2s class, CharStats / kCharCode "PA"
inline constexpr int kPaladinOfferId = -2;              // hire list: not a Hireling.txt Id
inline constexpr int kPaladinHireName = 0x7f00;         // C->S 0x36 name, past hireling NameLast
inline constexpr int kCompanionBagCols = 10, kCompanionBagRows = 4;
inline constexpr int kCompanionSkillCount = 30;
inline constexpr int kCompanionPickupReach = 3;         // cells: items this close are taken
inline constexpr int kCompanionFollowFar = 12;          // cells: farther, he teleports beside the player
inline constexpr int kCompanionMeleeReach = 2;          // cells

// Paladin Skills.txt ids (stock 1.14d). Used when the tables have no Skills rows.
inline constexpr std::array<int, 30> kPaladinSkillIds = { {
    96, 97, 98, 99, 100, 101, 102, 103, 104, 105,
    106, 107, 108, 109, 110, 111, 112, 113, 114, 115,
    116, 117, 118, 119, 120, 121, 122, 123, 124, 125,
} };

struct Companion {
    bool hired = false;
    bool dead = false;
    std::string name = "Paladin";
    int level = 1;
    std::uint32_t exp = 0;
    int life = 55, max_life = 55;
    int mana = 20, max_mana = 20;
    int str = 25, dex = 20;
    int skill_points = 0;
    int pinned_aura = -1;                               // Skills.txt id, -1 none
    int pinned_skill = -1;
    std::array<std::uint8_t, kCompanionSkillCount> skills{};
    std::vector<d2d::d2s::Item> items;                  // worn (location equipped) and backpack (stored, inventory)
};

struct CompanionStats {
    int level = 1, life = 55, mana = 20, str = 25, dex = 20;
    int dmg_min = 2, dmg_max = 6, defense = 10, attack_rating = 20;
};

// Experience to be `level` (same curve as a character's early levels: 50 * level^2).
[[nodiscard]] std::uint32_t companion_exp_for_level(int level);
[[nodiscard]] int companion_level_of(std::uint32_t exp);
CompanionStats companion_stats(const Companion& companion);

// Hire a fresh Paladin at the player's level (at least 1). Cost 0: Act 1 testing.
Companion make_companion(int player_level);
bool hire_companion(Companion& companion, int player_level);
int companion_resurrect_cost(int level);
bool resurrect_companion(Companion& companion);

// Body slot this Paladin would wear `item` in, 0 if he can't. Uses can_wear
// when the tables know the item; otherwise ItemTypes BodyLoc.
[[nodiscard]] int companion_wear_slot(const Tables& tables, const d2d::d2s::Item& item, const Companion& companion);

// Give the held item: a matching body slot if empty or swapped, else the backpack.
// Returns the item that comes back to the hand, if any.
std::optional<d2d::d2s::Item> companion_give(Companion& companion, d2d::d2s::Item item, const Tables& tables, int slot);

// Take worn slot 1..10 or backpack cell (column, row) into the hand.
std::optional<d2d::d2s::Item> companion_take_slot(Companion& companion, int slot);
std::optional<d2d::d2s::Item> companion_take_cell(Companion& companion, int column, int row);

// Pick up a ground item: auto-equip if a slot is free and he can wear it, else backpack.
// False when neither fits (the item stays on the ground).
bool companion_pickup(Companion& companion, d2d::d2s::Item item, const Tables& tables);

// Skill tree: index 0..29 of the Paladin's class skills.
[[nodiscard]] int companion_skill_id(const Tables& tables, int skill_index);
[[nodiscard]] int companion_skill_level(const Companion& companion, int skill_index);
bool companion_can_learn(const Tables& tables, const Companion& companion, int skill_index);
bool companion_learn(const Tables& tables, Companion& companion, int skill_index);
bool companion_pin(const Tables& tables, Companion& companion, int skill_id, bool aura);

// Level from experience; one skill point a level gained.
void companion_gain_exp(Companion& companion, std::uint32_t amount);

// Sidecar beside the .d2s: `<name>.companion`. Vanilla .d2s is left alone.
[[nodiscard]] std::filesystem::path companion_path(const std::filesystem::path& save_dir, std::string_view character_name);
[[nodiscard]] std::string companion_write(const Companion& companion);
[[nodiscard]] std::optional<Companion> companion_read(std::string_view text);
bool companion_save_file(const std::filesystem::path& path, const Companion& companion);
[[nodiscard]] std::optional<Companion> companion_load_file(const std::filesystem::path& path);

// Hire-list offer shown at Kashya and the other merc NPCs.
[[nodiscard]] MercOffer companion_offer(int player_level);

}  // namespace d2d::rules
