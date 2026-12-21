// SPDX-License-Identifier: GPL-3.0-or-later
// The Paladin companion's rules (docs/companions.md): hire, gear, backpack,
// skills and the sidecar file. Not in the original game: kept apart from the
// 1:1 hireling rules (hire.hpp, merc.hpp).
#pragma once

#include "rules.hpp"

#include <d2s.hpp>
#include <d2s_items.hpp>
#include <hire.hpp>
#include <wear.hpp>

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
inline constexpr int kPaladinFirstSkill = 96;           // Skills.txt ids 96..125, Sacrifice to Salvation
inline constexpr int kSmite = 97, kHolyShield = 117;

struct Companion {
    bool hired = false;
    bool dead = false;
    std::string name = "Paladin";
    int level = 1;
    std::uint32_t exp = 0;
    int life = 55;                                      // as last saved; his maximum counts his gear
    int skill_points = 0;
    int pinned_aura = -1;                               // Skills.txt id, -1 none
    int pinned_skill = -1;                              // the attack he uses, -1 plain swings
    std::array<std::uint8_t, kCompanionSkillCount> skills{};
    std::vector<d2d::d2s::Item> items;                  // worn (location equipped) and backpack (stored, inventory)
    std::vector<std::string> unread;                    // a sidecar's item lines that couldn't be read: written back as they were
};

struct CompanionStats {
    int level = 1, life = 55, str = 25, dex = 20;
    int dmg_min = 2, dmg_max = 6, defense = 10, attack_rating = 20, resist = 0;
};

[[nodiscard]] std::uint32_t companion_exp_for_level(int level);
[[nodiscard]] int companion_level_of(std::uint32_t exp);
// His own stats at his level, without gear.
[[nodiscard]] CompanionStats companion_stats(int level);

[[nodiscard]] Companion make_companion(int player_level);
// A fresh Paladin at the player's level; refused while there is one, dead or alive.
bool hire_companion(Companion& companion, int player_level);
[[nodiscard]] int companion_resurrect_cost(int level);
bool resurrect_companion(Companion& companion);

// Strength and dexterity with his worn gear, for item requirements.
[[nodiscard]] Wearer companion_wearer(const Companion& companion);
// Whether `item` goes in body slot 1..10 at all.
[[nodiscard]] bool companion_can_wear(const Tables& tables, const Companion& companion, const d2d::d2s::Item& item, int slot, int required_level);
// `held` into body slot 1..10, or (0) wherever it goes: what it replaces comes back in `held`. False: refused, `held` as it was.
bool companion_wear(const Tables& tables, Companion& companion, std::optional<d2d::d2s::Item>& held, int slot, int required_level);
// `held` into the backpack at (column, row), or its first free spot when column < 0; at most one item swaps out.
bool companion_stow(const Tables& tables, Companion& companion, std::optional<d2d::d2s::Item>& held, int column, int row);
std::optional<d2d::d2s::Item> companion_take_slot(const Tables& tables, Companion& companion, int slot);
// The backpack item covering cell (column, row).
std::optional<d2d::d2s::Item> companion_take_cell(const Tables& tables, Companion& companion, int column, int row);

// Takes a ground item: worn when he can and the place is free, else into the
// backpack when it's worth carrying. False: it stays on the ground.
bool companion_pickup(const Tables& tables, Companion& companion, const d2d::d2s::Item& item, int required_level);

[[nodiscard]] int companion_skill_id(int skill_index);
[[nodiscard]] int companion_skill_index(int skill_id);  // -1: not a Paladin skill
[[nodiscard]] bool companion_can_learn(const Tables& tables, const Companion& companion, int skill_index);
bool companion_learn(const Tables& tables, Companion& companion, int skill_index);
// Uses a learned skill as his aura or his attack; the one in use already: stops using it.
bool companion_pin(Companion& companion, int skill_id, bool aura);

// `amount` more experience, levels up to `level_cap`: how many levels he gained, a skill point each.
int companion_gain_exp(Companion& companion, std::uint32_t amount, int level_cap);

// Sidecar beside the .d2s: `<name>.companion`. With `item_tables` an item is
// saved bit for bit as a .d2s holds it; without them only its plain fields.
[[nodiscard]] std::filesystem::path companion_path(const std::filesystem::path& save_dir, std::string_view character_name);
[[nodiscard]] std::string companion_write(const Companion& companion, const d2d::d2s::ItemTables* item_tables);
[[nodiscard]] std::optional<Companion> companion_read(std::string_view text, const d2d::d2s::ItemTables* item_tables);
// "" when written, else why not (the old file is untouched).
[[nodiscard]] std::string companion_save_file(const std::filesystem::path& path, const Companion& companion, const d2d::d2s::ItemTables* item_tables);

// Hire-list offer shown at Kashya and the other merc NPCs.
[[nodiscard]] MercOffer companion_offer(int player_level);

}  // namespace d2d::rules
