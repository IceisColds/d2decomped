// SPDX-License-Identifier: GPL-3.0-or-later
// The session's autopilot overlay: gathers what the panel shows and draws it
// on the frame. The panel itself is autopilot/panel.hpp.
#pragma once

#include "autopilot/panel.hpp"

#include <autopilot.hpp>

#include <cstdint>
#include <string_view>
#include <vector>

namespace d2d::client {

struct Scene;
struct ClientSession;

[[nodiscard]] std::string_view build_name(d2d::autopilot::Build build, int character_class);

class AutopilotHud {
public:
    void draw(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const ClientSession& session, int mouse_x, int mouse_y);
    // A left press. True when the overlay took it. `open_party`: open the offline party roster.
    bool press(int mouse_x, int mouse_y, const ClientSession& session, d2d::autopilot::Brain& brain, bool& open_party);
    // A left button let go: true when the press was the overlay's, so what's under it doesn't act on the release.
    bool release();
    // Whether (x, y) is on the overlay, for right presses too.
    [[nodiscard]] bool covers(int mouse_x, int mouse_y, const ClientSession& session) const;
    [[nodiscard]] bool open() const { return panel_.expanded(); }
    void close() { panel_.collapse(); }

private:
    autopilot_ui::Panel panel_;
    bool pressed_ = false;
};

}  // namespace d2d::client
