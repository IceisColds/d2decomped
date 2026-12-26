// SPDX-License-Identifier: GPL-3.0-or-later
// Definitions for materials.hpp.
#include "materials.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <string_view>

namespace d2d::rules {

namespace {

// unverified (source: memory, and the codes d2d already names in
// item_text.cpp kOrangeCodes, quests.hpp kChipped / kStandard and
// quests_act4.hpp): that Misc.txt has each of them.
// tests/game/test_stash_real_tables.cpp asks the player's own tables.
constexpr std::array<MaterialSlot, 79> kSlots = [] {
    std::array<MaterialSlot, 79> out{};
    std::size_t count = 0;
    // A gem or skull a column, chipped to perfect going down.
    constexpr std::string_view kGems[7][5] = {
        { "gcv", "gfv", "gsv", "gzv", "gpv" }, { "gcy", "gfy", "gsy", "gly", "gpy" }, { "gcb", "gfb", "gsb", "glb", "gpb" }, { "gcg", "gfg", "gsg", "glg", "gpg" },
        { "gcr", "gfr", "gsr", "glr", "gpr" }, { "gcw", "gfw", "gsw", "glw", "gpw" }, { "skc", "skf", "sku", "skl", "skz" },
    };
    for (int col = 0; col < 7; ++col)
        for (int row = 0; row < 5; ++row) out[count++] = { kGems[col][row], col, row, false };
    // The keys, then the organs they open; the essences, then the token they make.
    constexpr std::string_view kUber[2][3] = { { "pk1", "pk2", "pk3" }, { "dhn", "bey", "mbr" } };
    for (int row = 0; row < 2; ++row)
        for (int col = 0; col < 3; ++col) out[count++] = { kUber[row][col], 7 + col, row, true };
    out[count++] = { "tes", 7, 2, true };
    out[count++] = { "ceh", 8, 2, true };
    out[count++] = { "bet", 7, 3, true };
    out[count++] = { "fed", 8, 3, true };
    out[count++] = { "toa", 7, 4, true };
    constexpr std::string_view kRunes[33] = { "r01", "r02", "r03", "r04", "r05", "r06", "r07", "r08", "r09", "r10", "r11", "r12", "r13", "r14", "r15", "r16", "r17",
                                              "r18", "r19", "r20", "r21", "r22", "r23", "r24", "r25", "r26", "r27", "r28", "r29", "r30", "r31", "r32", "r33" };
    for (int rune = 0; rune < 33; ++rune) out[count++] = { kRunes[rune], rune % kMaterialColumns, 5 + rune / kMaterialColumns, true };
    return out;
}();

}  // namespace

std::span<const MaterialSlot> material_slots() { return kSlots; }

const MaterialSlot* material_slot(std::string_view code, bool expansion) {
    const auto found = std::ranges::find(kSlots, code, &MaterialSlot::code);
    return found == kSlots.end() || (found->expansion && !expansion) ? nullptr : &*found;
}

}  // namespace d2d::rules
