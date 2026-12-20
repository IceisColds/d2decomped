// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/hud.hpp"

#include "common.hpp"
#include "scene.hpp"
#include "ui.hpp"

#include <autopilot.hpp>
#include <font.hpp>
#include <palette.hpp>

#include <format>
#include <string>

namespace d2d::client {

namespace {

constexpr int kHudX = 8, kHudY = 8, kHudW = 292, kHudH = 86;
constexpr int kPauseX = 16, kPauseY = 68, kPauseW = 70, kPauseH = 18;
constexpr int kModeX = 92, kModeY = 68, kModeW = 88, kModeH = 18;
constexpr int kFarmX = 186, kFarmY = 68, kFarmW = 104, kFarmH = 18;

bool inside(int mouse_x, int mouse_y, int left, int top, int width, int height) {
    return mouse_x >= left && mouse_y >= top && mouse_x < left + width && mouse_y < top + height;
}

}  // namespace

void draw_autopilot_hud(std::vector<std::uint8_t>& framebuffer, const Scene& scene,
                        const d2d::autopilot::Status& status) {
    if (!status.enabled) return;
    shade_box(framebuffer, kHudX, kHudY, kHudW, kHudH);
    const auto& pal = scene.act_pal.entries().empty() ? scene.pal : scene.act_pal;
    const auto& font = scene.font_small.line_height() > 0 ? scene.font_small : scene.font;
    const int frame_w = fb_width(framebuffer);
    const auto line = [&](int y, const std::string& text, std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
        font.draw_tinted(framebuffer, std::uint32_t(frame_w), kScreenHeight, pal, kHudX + 8, y, text, red, green, blue);
    };
    line(kHudY + 6, std::string(d2d::autopilot::mode_label(status.mode, status.paused, status.enabled)), 255, 220, 80);
    line(kHudY + 20, std::format("{}  {}", d2d::autopilot::difficulty_label(status.difficulty), status.objective), 230, 230, 230);
    line(kHudY + 34, std::format("Lvl {}   Runs {}   Deaths {}   Chickens {}",
                                 status.character_level, status.runs, status.deaths, status.chickens), 200, 200, 200);
    line(kHudY + 48, std::format("Farm: {}", d2d::autopilot::farm_name(status.farm_target)), 180, 210, 255);
    line(kPauseY + 3, status.paused ? "Resume" : "Pause", 255, 255, 255);
    font.draw_tinted(framebuffer, std::uint32_t(frame_w), kScreenHeight, pal, kModeX, kModeY + 3,
                     status.mode == d2d::autopilot::Mode::farming ? "Leveling" : "Farming", 255, 255, 255);
    font.draw_tinted(framebuffer, std::uint32_t(frame_w), kScreenHeight, pal, kFarmX, kFarmY + 3, "Next farm", 255, 255, 255);
}

AutopilotHudHit autopilot_hud_hit(int mouse_x, int mouse_y, bool enabled) {
    if (!enabled) return AutopilotHudHit::none;
    if (inside(mouse_x, mouse_y, kPauseX, kPauseY, kPauseW, kPauseH)) return AutopilotHudHit::pause;
    if (inside(mouse_x, mouse_y, kModeX, kModeY, kModeW, kModeH)) return AutopilotHudHit::mode;
    if (inside(mouse_x, mouse_y, kFarmX, kFarmY, kFarmW, kFarmH)) return AutopilotHudHit::farm;
    if (inside(mouse_x, mouse_y, kHudX, kHudY, kHudW, kHudH)) return AutopilotHudHit::none;
    return AutopilotHudHit::none;
}

}  // namespace d2d::client
