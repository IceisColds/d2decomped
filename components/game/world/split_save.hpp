// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

namespace d2d::game {

struct World;

// Save the full local roster between split turns, including the leader's party folder.
[[nodiscard]] std::string save_split_party(World& world);

}  // namespace d2d::game
