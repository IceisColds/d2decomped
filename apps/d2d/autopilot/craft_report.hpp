// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <functional>
#include <string>
#include <vector>

namespace d2d::game { struct World; }

namespace d2d::client::autopilot_ui {

struct Ingredient {
    std::string name, source;
    int have = 0, need = 0;
};

struct CraftOption {
    std::string name;
    std::vector<Ingredient> parts;
    int missing = 0;
    bool verified = false;
};

struct CraftReport {
    std::vector<CraftOption> options;
    int ready = 0;
    bool shared = false, cube = false;
};

using CraftScan = std::function<CraftReport()>;

// A read-only snapshot of ingredients for the leader's offline Cube recipes.
[[nodiscard]] CraftReport scan_crafts(const game::World& world);

}  // namespace d2d::client::autopilot_ui
