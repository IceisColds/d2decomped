// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// The shared stash against the player's own 1.14d tables: every material is
// an item there, and every enabled unique and set item has a grail slot.
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <grail.hpp>
#include <materials.hpp>
#include <rules.hpp>

#include <cassert>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>

namespace fs = std::filesystem;
using namespace d2d::rules;

int main() try {
    const char* mpq_dir = std::getenv("D2_MPQ_DIR");
    const char* home = std::getenv("HOME");
    const fs::path data_dir = mpq_dir ? fs::path(mpq_dir) : fs::path(home ? home : "") / "Workspace/private/diablo2";
    if (!fs::exists(data_dir / "d2data.mpq")) { std::printf("SKIP: no d2data.mpq in %s\n", data_dir.string().c_str()); return D2D_TEST_SKIPPED; }
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    const auto data = d2d::game::load_game_data(data_dir, patch ? fs::path(patch) : fs::path{}, 0x1234);
    assert(data);
    if (!data->patched) { std::printf("SKIP: needs the 1.14d data (D2_PATCH_INSTALLER)\n"); return D2D_TEST_SKIPPED; }
    const auto& tables = data->rules;
    int missing = 0;
    for (const auto& slot : material_slots()) {
        const auto base = tables.item_base.find(std::string(slot.code));
        if (base == tables.item_base.end()) { std::printf("not an item: %s\n", std::string(slot.code).c_str()); ++missing; continue; }
        if ((base->second.version >= 100) != slot.expansion) { std::printf("the other game's: %s\n", std::string(slot.code).c_str()); ++missing; }
    }
    const auto grail = grail_of(tables, true);
    const auto check = [&](GrailKind kind, const auto& rows) {
        for (std::size_t row = 0; row < rows.size(); ++row) {
            const auto base = tables.item_base.find(rows[row].code);
            if (!rows[row].enabled || base == tables.item_base.end() || base->second.quest != 0) continue;
            if (!grail.by_row.contains({ kind, int(row) })) { std::printf("no slot: %s\n", rows[row].index.c_str()); ++missing; }
        }
    };
    check(GrailKind::kUnique, tables.uniques);
    check(GrailKind::kSet, tables.sets);
    for (std::size_t category = 0; category < grail.categories.size(); ++category)
        std::printf("%s: %d\n", std::string(grail.categories[category]).c_str(), grail.first[category + 1] - grail.first[category]);
    assert(missing == 0);
    std::puts("test_stash_real_tables: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_stash_real_tables: %s\n", error.what());
    return 1;
}
