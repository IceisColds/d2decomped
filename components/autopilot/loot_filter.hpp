// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <filesystem>
#include <string_view>

namespace d2d::autopilot {

enum class RareFamily { amulet, boots, gloves, circlet };
inline constexpr std::array<std::string_view, 4> kFamilyNames{ "Amulets", "Boots", "Gloves", "Circlets" };

struct LootFilter {
    // Negative thresholds disable the trade rule and restore ordinary item handling.
    std::array<float, kFamilyNames.size()> stash{ 4, 4, 4, 4 };
    float highlight = 5.f;
    float poison = 0.5f;
    int rune_from = 34;  // above Zod
    std::array<bool, 34> reserved{};
    int small_charm_life = 0;
    bool skillers = false, auto_cube = true;

    [[nodiscard]] bool reserves(std::string_view code) const;
};

[[nodiscard]] LootFilter load_filter(const std::filesystem::path& file);
[[nodiscard]] const LootFilter& loot_filter();
// Persist the panel's thresholds before applying them to all offline heroes.
[[nodiscard]] bool save_thresholds(const LootFilter& edited);

}  // namespace d2d::autopilot
