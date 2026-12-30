// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cstdint>

namespace d2d::game {

enum class HitSource { player, hireling, pet, ongoing, unknown };

// The game applies one combined poison/bleed/regen delta. Don't split it
// between different owners or use kill credit as a damage estimate.
[[nodiscard]] constexpr int ongoing_owner(bool poison, int poisoner, bool bleed, int bleeder) {
    if (poison && bleed && poisoner != bleeder) return -1;
    return poison ? poisoner : bleed ? bleeder : -1;
}

[[nodiscard]] constexpr int ongoing_loss(int life, int whole) {
    return int(std::clamp<std::int64_t>(std::int64_t(whole) * 256, 0, std::max(0, life)));
}

}  // namespace d2d::game
