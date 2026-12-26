// SPDX-License-Identifier: GPL-3.0-or-later
// Definitions for grail.hpp.
#include "grail.hpp"

#include "item_price.hpp"
#include "rules.hpp"

#include <d2s_items.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace d2d::rules {

namespace {

constexpr int kExpansionVersion = 100;

// A category and the ItemTypes codes whose items (theirs or a type under
// them) go in it.
// unverified (source: memory; d2d's own code names most of these types):
// a type that isn't in ItemTypes.txt sends its items to the "Other" of
// their kind, never out of the grail.
struct Category { std::string_view name; std::array<std::string_view, 4> types; };
constexpr std::array kCategories{
    Category{ "Helms", { "helm" } },
    Category{ "Armor", { "tors" } },
    Category{ "Shields", { "shld" } },
    Category{ "Gloves", { "glov" } },
    Category{ "Belts", { "belt" } },
    Category{ "Boots", { "boot" } },
    Category{ "Swords", { "swor" } },
    Category{ "Axes", { "axe" } },
    Category{ "Maces", { "mace", "club", "hamm", "scep" } },
    Category{ "Spears and Polearms", { "spea", "pole" } },
    Category{ "Bows and Crossbows", { "bow", "xbow" } },
    Category{ "Staves and Wands", { "staf", "wand", "orb" } },
    Category{ "Other Weapons", {} },
    Category{ "Rings and Amulets", { "ring", "amul" } },
    Category{ "Jewels and Charms", { "jewl", "char" } },
    Category{ "Sets", {} },
    Category{ "Runes", {} },
};
constexpr int kArmor = 1, kOtherWeapons = 12, kSmall = 14, kSets = 15, kRunes = 16;

int category_of(const Tables& tables, const std::string& code) {
    const auto info = tables.item_info.find(code);
    if (info == tables.item_info.end()) return kSmall;
    for (std::size_t i = 0; i < kCategories.size(); ++i)
        for (const auto type : kCategories[i].types)
            if (!type.empty() && type_is(tables, info->second.type, type)) return int(i);
    constexpr int kArmorKind = 1, kWeaponKind = 2;   // ItemInfo::kind
    return info->second.kind == kWeaponKind ? kOtherWeapons : info->second.kind == kArmorKind ? kArmor : kSmall;
}

bool has_slot(const Tables& tables, const Special& row, bool expansion) {
    const auto base = tables.item_base.find(row.code);
    if (!row.enabled || base == tables.item_base.end() || base->second.quest != 0) return false;
    return expansion || (row.version < kExpansionVersion && base->second.version < kExpansionVersion);
}

// "r01" .. "r33": its number; 0 for anything else.
int rune_number(std::string_view code) {
    int number = 0;
    if (code.size() != 3 || code[0] != 'r') return 0;
    const auto [end, error] = std::from_chars(code.data() + 1, code.data() + code.size(), number);
    return error == std::errc{} && end == code.data() + code.size() && number >= 1 && number <= 33 ? number : 0;
}

}  // namespace

int Grail::pages(int category) const {
    if (category < 0 || std::size_t(category) >= categories.size()) return 0;
    return (first[std::size_t(category) + 1] - first[std::size_t(category)] + kGrailPageSize - 1) / kGrailPageSize;
}

std::pair<int, int> Grail::page_slots(int category, int page) const {
    if (page < 0 || page >= pages(category)) return { 0, 0 };
    const int start = first[std::size_t(category)] + page * kGrailPageSize;
    return { start, std::min(start + kGrailPageSize, first[std::size_t(category) + 1]) };
}

Grail grail_of(const Tables& tables, bool expansion) {
    std::array<std::vector<GrailSlot>, kCategories.size()> sorted;
    for (std::size_t row = 0; row < tables.uniques.size(); ++row) {
        const auto& unique = tables.uniques[row];
        if (!has_slot(tables, unique, expansion)) continue;
        sorted[std::size_t(category_of(tables, unique.code))].push_back({ .kind = GrailKind::kUnique, .row = int(row), .code = unique.code });
    }
    for (std::size_t row = 0; row < tables.sets.size(); ++row)
        if (has_slot(tables, tables.sets[row], expansion)) sorted[kSets].push_back({ .kind = GrailKind::kSet, .row = int(row), .code = tables.sets[row].code });
    std::ranges::stable_sort(sorted[kSets], {}, [&](const GrailSlot& slot) {
        const auto& piece = tables.sets[std::size_t(slot.row)];
        return std::pair{ piece.set, piece.member };
    });
    if (expansion)
        for (const auto& [code, base] : tables.item_base)
            if (const int number = rune_number(code); number > 0) sorted[kRunes].push_back({ .kind = GrailKind::kRune, .row = number, .code = code });
    std::ranges::sort(sorted[kRunes], {}, &GrailSlot::row);

    Grail grail;
    for (std::size_t i = 0; i < sorted.size(); ++i) {
        if (sorted[i].empty()) continue;
        grail.first.push_back(int(grail.slots.size()));
        for (auto& slot : sorted[i]) {
            slot.category = int(grail.categories.size());
            grail.by_row[{ slot.kind, slot.row }] = int(grail.slots.size());
            grail.slots.push_back(std::move(slot));
        }
        grail.categories.push_back(kCategories[i].name);
    }
    grail.first.push_back(int(grail.slots.size()));
    return grail;
}

int grail_slot(const Grail& grail, const d2d::d2s::Item& item) {
    constexpr int kSetQuality = 5, kUniqueQuality = 7;
    std::pair key{ GrailKind::kRune, rune_number(item.code) };
    if (item.quality == kUniqueQuality) key = { GrailKind::kUnique, item.unique_id };
    else if (item.quality == kSetQuality) key = { GrailKind::kSet, item.set_id };
    if (key.first != GrailKind::kRune && !item.identified) return -1;
    const auto found = grail.by_row.find(key);
    return found == grail.by_row.end() ? -1 : found->second;
}

}  // namespace d2d::rules
