// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace d2d::game { struct World; }

namespace d2d::autopilot {

// The current turn's allies. Shared-screen games retain their roster rules.
[[nodiscard]] bool fighting_alone(const d2d::game::World& world);
[[nodiscard]] bool follower_here(const d2d::game::World& world);
[[nodiscard]] bool rescue_here(const d2d::game::World& world);

}  // namespace d2d::autopilot
