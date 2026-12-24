// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// Every throwing weapon has its own Missiles.txt row (weapons.txt missiletype), not only the first of those that share
// one: a War Javelin flies as a Javelin does, a Balanced Axe as a Throwing Axe. What doesn't stack isn't thrown.

#include <fight.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>

namespace fs = std::filesystem;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    const auto data = d2d::game::load_game_data(root, patch ? fs::path(patch) : fs::path{}, 4660);
    assert(data);
    for (const auto& [code, missile] : { std::pair{ "jav", "javelin" }, std::pair{ "9ja", "javelin" }, std::pair{ "7ja", "javelin" }, std::pair{ "ama", "pilum" },
                                         std::pair{ "amf", "pilum" }, std::pair{ "9gl", "glaive" }, std::pair{ "tax", "throwaxe" }, std::pair{ "7b8", "throwaxe" }, std::pair{ "7bk", "throwknife" } }) {
        const bool flies = d2d::game::throwable(*data, code) && data->thrown.at(code) == missile;
        if (!flies) std::fprintf(stderr, "%s isn't thrown as %s\n", code, missile);
        assert(flies);
    }
    for (const char* code : { "hax", "ssd" }) {
        const bool held = !d2d::game::throwable(*data, code);
        assert(held);
    }
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_throwable_bases: %s\n", error.what());
    return 1;
}
