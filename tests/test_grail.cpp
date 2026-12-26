// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: rules
// The grail's slots (rules/items/grail.hpp) from made-up tables: which rows
// have one, which category it's in, and which slot an item fills.
#include <grail.hpp>

#include <rules.hpp>

#include <d2s_items.hpp>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace d2d::rules;

namespace {

struct Made {
    Tables tables;
    void base(const std::string& code, const std::string& type, int kind = 0) {
        tables.item_info[code].type = type;
        tables.item_info[code].kind = kind;
        tables.item_base[code];
    }
    void type(const std::string& code, const std::string& parent) { tables.types[code].equiv[0] = parent; }
    Special& unique(const std::string& code, const std::string& name) {
        auto& row = tables.uniques.emplace_back();
        row.code = code;
        row.index = name;
        return row;
    }
    Special& member(const std::string& code, int set, int place) {
        auto& row = tables.sets.emplace_back();
        row.code = code;
        row.set = set;
        row.member = place;
        return row;
    }
    Made() {
        type("circ", "helm");
        type("helm", "");
        type("ring", "");
        type("swor", "");
        base("uap", "helm", 1);
        base("ci0", "circ", 1);
        base("rin", "ring");
        base("7cr", "swor", 2);
        base("odd", "odd!", 2);
        base("msf", "swor", 2);
        tables.item_base["msf"].quest = 10;
        base("new", "swor", 2);
        tables.item_base["new"].version = 100;
        base("r01", "rune");
        base("r02", "rune");
        base("r30", "rune");
    }
};

std::string_view category(const Grail& grail, int slot) { return grail.categories[std::size_t(grail.slots[std::size_t(slot)].category)]; }

d2d::d2s::Item found(int quality, int row) {
    d2d::d2s::Item item;
    item.code = "rin";
    item.quality = quality;
    item.identified = true;
    (quality == 7 ? item.unique_id : item.set_id) = row;
    return item;
}

void slots() {
    Made made;
    made.unique("7cr", "Sword");                             // 0
    made.unique("uap", "Shako").ladder = true;               // 1
    made.unique("rin", "Off").enabled = false;               // 2
    made.unique("msf", "Staff of Kings");                    // 3: a quest item
    made.unique("gone", "No base");                          // 4
    made.unique("", "Expansion");                            // 5: a heading row
    made.unique("rin", "Rainbow Facet");                     // 6
    made.unique("rin", "Rainbow Facet");                     // 7
    made.unique("ci0", "Circlet").version = 100;             // 8
    made.unique("new", "New base");                          // 9
    made.unique("odd", "Odd");                               // 10
    made.member("rin", 1, 0);                                // 0
    made.member("uap", 0, 1);                                // 1
    made.member("7cr", 0, 0);                                // 2
    const auto grail = grail_of(made.tables, true);
    const auto has = [&](GrailKind kind, int row) { return grail.by_row.contains({ kind, row }); };
    for (const int row : { 0, 1, 6, 7, 8, 9, 10 }) assert(has(GrailKind::kUnique, row));
    for (const int row : { 2, 3, 4, 5 }) assert(!has(GrailKind::kUnique, row));
    assert(grail.slots.size() == 7 + 3 + 3);
    const auto where = [&](GrailKind kind, int row) { return category(grail, grail.by_row.at({ kind, row })); };
    assert(where(GrailKind::kUnique, 1) == "Helms" && where(GrailKind::kUnique, 8) == "Helms" && where(GrailKind::kUnique, 0) == "Swords");
    assert(where(GrailKind::kUnique, 6) == "Rings and Amulets" && where(GrailKind::kUnique, 10) == "Other Weapons");
    assert(where(GrailKind::kSet, 0) == "Sets" && where(GrailKind::kRune, 30) == "Runes");
    // A set's pieces together, in their own order.
    const int first = grail.by_row.at({ GrailKind::kSet, 2 });
    assert(grail.by_row.at({ GrailKind::kSet, 1 }) == first + 1 && grail.by_row.at({ GrailKind::kSet, 0 }) == first + 2);
    // Only the categories with something in them, each slot in the range its category says.
    assert((grail.categories == std::vector<std::string_view>{ "Helms", "Swords", "Other Weapons", "Rings and Amulets", "Sets", "Runes" }));
    assert(grail.first.size() == grail.categories.size() + 1 && grail.first.back() == int(grail.slots.size()));
    for (std::size_t slot = 0; slot < grail.slots.size(); ++slot) {
        const auto group = std::size_t(grail.slots[slot].category);
        assert(int(slot) >= grail.first[group] && int(slot) < grail.first[group + 1]);
    }
    const auto classic = grail_of(made.tables, false);
    assert(!classic.by_row.contains({ GrailKind::kUnique, 8 }) && !classic.by_row.contains({ GrailKind::kUnique, 9 }));
    assert(classic.by_row.contains({ GrailKind::kUnique, 0 }) && !classic.by_row.contains({ GrailKind::kRune, 1 }));
}

void pages() {
    Made made;
    for (int i = 0; i < 31; ++i) made.unique("7cr", "Sword");
    const auto grail = grail_of(made.tables, true);
    assert(grail.pages(0) == 3 && grail.pages(-1) == 0 && grail.pages(int(grail.categories.size())) == 0);
    assert((grail.page_slots(0, 0) == std::pair{ 0, 15 }) && (grail.page_slots(0, 2) == std::pair{ 30, 31 }));
    assert((grail.page_slots(1, 0) == std::pair{ 31, 34 }));                    // the three runes
    for (const auto& [category, page] : { std::pair{ 0, 3 }, std::pair{ 0, -1 }, std::pair{ -1, 0 }, std::pair{ 9, 0 } }) {
        const auto none = grail.page_slots(category, page);
        assert(none.first == none.second);
    }
}

void items() {
    Made made;
    made.unique("rin", "Ring");
    made.member("rin", 0, 0);
    const auto grail = grail_of(made.tables, true);
    const int unique = grail.by_row.at({ GrailKind::kUnique, 0 }), member = grail.by_row.at({ GrailKind::kSet, 0 });
    assert(grail_slot(grail, found(7, 0)) == unique && grail_slot(grail, found(5, 0)) == member);
    auto unread = found(7, 0);
    unread.identified = false;
    assert(grail_slot(grail, unread) == -1);
    assert(grail_slot(grail, found(6, 0)) == -1);            // a rare
    assert(grail_slot(grail, found(7, 99)) == -1 && grail_slot(grail, found(7, -1)) == -1);
    auto upgraded = found(7, 0);
    upgraded.code = "uap";                                   // the cube made it another base
    upgraded.ethereal = true;
    assert(grail_slot(grail, upgraded) == unique);
    d2d::d2s::Item rune;
    rune.code = "r30";
    assert(grail_slot(grail, rune) == grail.by_row.at({ GrailKind::kRune, 30 }));
    rune.code = "r31";                                       // the tables here have none
    assert(grail_slot(grail, rune) == -1);
    d2d::d2s::Item runeword = found(2, 0);
    runeword.runeword = true;
    assert(grail_slot(grail, runeword) == -1);
}

}  // namespace

int main() try {
    slots();
    pages();
    items();
    std::puts("test_grail: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_grail: %s\n", error.what());
    return 1;
}
