// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <string>

namespace d2d::client {

struct GrailFind {
    std::int64_t millis = 0; // UTC pickup time, even if identified later
    int difficulty = 0;
    std::string hero, area;
    std::string leader, target; // selected at pickup, empty on older records
};

struct GrailEntry {
    std::string name, category;
    int copies = 0, ethereal = 0;
    GrailFind first, first_ethereal;
};

}  // namespace d2d::client
