// SPDX-License-Identifier: GPL-3.0-or-later
// Compact autopilot overlay: mode, objective, level, runs, deaths.
#pragma once

#include <autopilot.hpp>

#include <cstdint>
#include <vector>

namespace d2d::client {

struct Scene;

class AutopilotHud {
    enum class Menu { none, farm, build };
    Menu menu_ = Menu::none;

public:
    void draw(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const d2d::autopilot::Status& status, int character_class) const;
    bool press(int mouse_x, int mouse_y, d2d::autopilot::Brain& brain);
    bool open() const { return menu_ != Menu::none; }
    void close() { menu_ = Menu::none; }
};

}  // namespace d2d::client
