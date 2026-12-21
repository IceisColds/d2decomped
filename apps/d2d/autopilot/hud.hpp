// SPDX-License-Identifier: GPL-3.0-or-later
// Compact autopilot overlay: mode, objective, level, runs, deaths.
#pragma once

#include <autopilot.hpp>

#include <cstdint>
#include <vector>

namespace d2d::client {

struct Scene;

enum class AutopilotHudHit { none, pause, mode, farm };

void draw_autopilot_hud(std::vector<std::uint8_t>& framebuffer, const Scene& scene,
                        const d2d::autopilot::Status& status);
[[nodiscard]] AutopilotHudHit autopilot_hud_hit(int mouse_x, int mouse_y, bool enabled);

}  // namespace d2d::client
