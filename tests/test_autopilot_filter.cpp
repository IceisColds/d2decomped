// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <loot_filter.hpp>

#include <cassert>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>

int main() try {
    using namespace d2d::autopilot;
    const auto file = std::filesystem::temp_directory_path() / ("d2d-filter-" + std::to_string(std::random_device{}()) + ".cfg");
    {
        std::ofstream output(file);
        output << "Gloves = 5.0\nBoots = off\nRings = 4.5\nAmulets = 6.5\nCirclets = 3junk\n"
               << "Highlight = off\nPoison = 1\nRuneFrom = 20\nKeepR08 = on\nAutoCube = off\nSmallCharmLife = 18\nSkillers = on\n";
        output.close();
        assert(output);
    }
    const auto custom = load_filter(file);
    const bool removed = std::filesystem::remove(file);
    assert(removed);
    assert(custom.stash[0] == 4.f && custom.stash[1] < 0 && custom.stash[2] == 5.f && custom.stash[3] == 4.f);
    assert(custom.poison == 1.f && custom.skillers && custom.small_charm_life == 18);
    assert(custom.highlight < 0 && !custom.auto_cube);
    assert(custom.reserves("r08") && !custom.reserves("r19") && custom.reserves("r20") && !custom.reserves("r34"));
    std::puts("autopilot filter: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_filter: %s\n", error.what());
    return 1;
}
