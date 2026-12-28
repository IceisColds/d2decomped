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

struct RuneBase {
    std::string label, heroes;
    float gain = 0;
};

struct CraftOption {
    std::string name;
    std::vector<Ingredient> parts;
    int missing = 0;
    bool verified = false;
    std::string types;
    std::vector<RuneBase> bases;
};

struct CraftReport {
    std::vector<CraftOption> options;
    int ready = 0;
    bool shared = false, cube = false, words = false;
};

using CraftScan = std::function<CraftReport(bool)>;

// A read-only snapshot of ingredients for the leader's offline Cube recipes or runewords.
[[nodiscard]] CraftReport scan_crafts(const game::World& world, bool words = false);

}  // namespace d2d::client::autopilot_ui
