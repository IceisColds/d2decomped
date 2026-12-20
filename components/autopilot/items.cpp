// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot.hpp"

#include <d2s_items.hpp>

#include <algorithm>
#include <string_view>

namespace d2d::autopilot {

namespace {

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix;
}

bool is_rune(std::string_view code) {
    return code.size() == 3 && code[0] == 'r' && code[1] >= '0' && code[1] <= '3';
}

bool is_gem(std::string_view code) {
    return starts_with(code, "gc") || starts_with(code, "gf") || starts_with(code, "gs")
        || starts_with(code, "gz") || starts_with(code, "gp") || starts_with(code, "gl")
        || starts_with(code, "sk");
}

bool is_charm(std::string_view code) {
    return code == "cm1" || code == "cm2" || code == "cm3";
}

bool is_jewelry(std::string_view code) {
    return code == "rin" || code == "amu" || code == "jew";
}

bool is_tome(std::string_view code) {
    return code == "tbk" || code == "ibk" || code == "tsc" || code == "isc" || code == "key";
}

}  // namespace

bool is_healing(std::string_view code) {
    return starts_with(code, "hp") || code == "rvs" || code == "rvl";
}

bool is_mana(std::string_view code) {
    return starts_with(code, "mp");
}

bool is_rejuv(std::string_view code) {
    return code == "rvs" || code == "rvl";
}

bool is_potion(std::string_view code) {
    return is_healing(code) || is_mana(code) || starts_with(code, "vps")
        || starts_with(code, "yps") || starts_with(code, "wms");
}

ItemFate item_fate(const ItemView& item, int character_level) {
    if (item.location == d2d::d2s::item_location::kEquipped) return ItemFate::wear;
    if (item.location == d2d::d2s::item_location::kBelt) return ItemFate::belt;
    if (is_potion(item.code) || is_tome(item.code)) return ItemFate::keep;
    if (!item.identified && item.quality >= 4) return ItemFate::identify;
    if (is_rune(item.code) || is_gem(item.code) || is_charm(item.code) || is_jewelry(item.code))
        return ItemFate::stash;
    if (item.quality == 7 || item.quality == 5) return ItemFate::stash;   // unique / set
    if (item.quality == 6 && item.ilvl >= std::max(character_level - 5, 1)) return ItemFate::stash;
    if (item.socketed && item.sockets >= 2) return ItemFate::stash;
    if (item.quality >= 4 && item.ilvl + 8 >= character_level) return ItemFate::keep;
    return ItemFate::sell;
}

int potion_count(const Snapshot& snap, bool healing) {
    int count = 0;
    for (const auto& item : snap.items) {
        if (healing ? is_healing(item.code) : is_mana(item.code)) ++count;
    }
    return count;
}

int belt_slot_for(const Snapshot& snap, bool healing, bool mana, bool rejuv) {
    int slot = 0;
    for (const auto& item : snap.items) {
        if (item.location != d2d::d2s::item_location::kBelt) continue;
        if (rejuv && is_rejuv(item.code)) return item.slot >= 0 ? item.slot % 4 : slot;
        if (healing && is_healing(item.code) && !is_rejuv(item.code)) return item.slot >= 0 ? item.slot % 4 : slot;
        if (mana && is_mana(item.code)) return item.slot >= 0 ? item.slot % 4 : slot;
        ++slot;
    }
    return -1;
}

bool wants_upgrade(const ItemView& worn, const ItemView& found) {
    if (!found.identified && found.quality >= 4) return false;
    if (found.quality > worn.quality) return true;
    if (found.quality == worn.quality && found.ilvl > worn.ilvl + 2) return true;
    return false;
}

std::vector<RunewordNeed> early_runewords() {
    // Codes read in this repo: Steel r03+r01 (test_runeword), Spirit
    // r07+r10+r09+r11 (test_ladder_content), Ral/Ort/Tal r07/r08/r09
    // (quests_act5.hpp).
    return {
        { "Steel", { "r03", "r01" } },
        { "Spirit", { "r07", "r10", "r09", "r11" } },
    };
}

}  // namespace d2d::autopilot
