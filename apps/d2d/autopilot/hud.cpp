// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/hud.hpp"

#include "common.hpp"
#include "scene.hpp"
#include "ui.hpp"

#include <autopilot.hpp>
#include <font.hpp>
#include <palette.hpp>

#include <format>
#include <iterator>
#include <string>
#include <string_view>

namespace d2d::client {

namespace {

using d2d::autopilot::Build;
using d2d::autopilot::Mode;

// Keep the top strip clear for monster names and the left edge for portraits.
constexpr int kLeft = 80, kTop = 72, kWidth = 344;
constexpr int kButton = kWidth / 4, kRow = 21;
constexpr int kButtons = kTop + 65, kMenu = kButtons + kRow;
constexpr Build kBuilds[] = { Build::automatic, Build::leveling, Build::endgame };

std::string_view build_name(Build build, int character_class) {
    constexpr std::string_view leveling[] = { "Jab", "Fire Bolt", "Teeth", "Holy Fire / Zeal", "Bash", "Firestorm", "Fire Blast" };
    constexpr std::string_view endgame[] = { "Charged Strike", "Frozen Orb", "Bone Spear", "Blessed Hammer", "Concentrate", "Tornado", "Lightning Sentry" };
    if (build == Build::automatic) return "Auto";
    if (character_class < 0 || character_class >= int(std::size(leveling))) return "Unknown";
    return build == Build::leveling ? leveling[character_class] : endgame[character_class];
}

}  // namespace

void AutopilotHud::draw(std::vector<std::uint8_t>& framebuffer, const Scene& scene,
                        const d2d::autopilot::Status& status, int character_class) const {
    if (!status.enabled) return;
    using namespace d2d::autopilot;
    const auto& pal = scene.act_pal.entries().empty() ? scene.pal : scene.act_pal;
    const auto& font = scene.font_small.line_height() > 0 ? scene.font_small : scene.font;
    const auto text = [&](int left, int top, std::string_view value, bool gold = false) {
        font.draw_tinted(framebuffer, std::uint32_t(fb_width(framebuffer)), kScreenHeight, pal,
                         left, top, value, gold ? 255 : 216, gold ? 216 : 230, gold ? 110 : 245);
    };
    shade_box(framebuffer, kLeft, kTop, kWidth, kMenu - kTop);
    text(kLeft + 8, kTop + 6, mode_label(status.mode, status.paused, true), true);
    text(kLeft + 156, kTop + 6, std::format("{}   Lvl {}   {}", difficulty_label(status.difficulty), status.character_level, phase_label(status.phase)));
    text(kLeft + 8, kTop + 21, status.objective);
    text(kLeft + 8, kTop + 36, std::format("Runs {}    Deaths {}    Chickens {}", status.runs, status.deaths, status.chickens));
    text(kLeft + 8, kTop + 51, farm_name(status.farm_target), true);
    text(kLeft + 156, kTop + 51, std::format("Build  {}", build_name(status.build, character_class)), true);
    const std::string_view buttons[] = { status.paused ? "Resume" : "Pause", status.mode == Mode::farming ? "Leveling" : "Farming",
                                         menu_ == Menu::farm ? "Close" : "Target +", menu_ == Menu::build ? "Close" : "Build +" };
    for (int index = 0; index < int(std::size(buttons)); ++index) {
        const int left = kLeft + index * kButton;
        shade_box(framebuffer, left + 1, kButtons, kButton - 2, kRow - 1);
        text(left + 8, kButtons + 5, buttons[index], buttons[index] == "Close");
    }
    if (!open()) return;
    const auto row = [&](int index, std::string_view label, bool selected) {
        const int top = kMenu + index * kRow;
        shade_box(framebuffer, kLeft, top, kWidth, kRow);
        if (selected) shade_box(framebuffer, kLeft, top, kWidth, kRow);
        text(kLeft + 9, top + 5, label, selected);
        if (selected) text(kLeft + kWidth - 72, top + 5, "Selected", true);
    };
    if (menu_ == Menu::farm) {
        int index = 0;
        for (const auto key : farm_targets()) row(index++, farm_name(key), status.farm_target == key);
    } else {
        row(0, std::format("Auto   /   Switch from level {}", kEndgameLevel), status.build == Build::automatic);
        row(1, std::format("Leveling   /   {}", build_name(Build::leveling, character_class)), status.build == Build::leveling);
        row(2, std::format("Endgame   /   {}", build_name(Build::endgame, character_class)), status.build == Build::endgame);
    }
}

bool AutopilotHud::press(int mouse_x, int mouse_y, d2d::autopilot::Brain& brain) {
    const bool was_open = open();
    if (mouse_x < kLeft || mouse_x >= kLeft + kWidth || mouse_y < kTop) {
        close();
        return was_open;
    }
    if (mouse_y < kButtons) {
        close();
        return true;
    }
    if (mouse_y < kMenu) {
        const int button = (mouse_x - kLeft) / kButton;
        if (button == 0) brain.toggle_pause();
        if (button == 1) brain.cycle_mode();
        const Menu next = button == 2 ? Menu::farm : button == 3 ? Menu::build : Menu::none;
        menu_ = next == menu_ ? Menu::none : next;
        return true;
    }
    if (!was_open) return false;
    const auto index = std::size_t((mouse_y - kMenu) / kRow);
    if (menu_ == Menu::farm) {
        const auto targets = d2d::autopilot::farm_targets();
        if (index < targets.size()) {
            brain.set_farm_target(targets[index]);
            brain.set_mode(Mode::farming);
        }
    } else if (index < std::size(kBuilds)) {
        brain.set_build(kBuilds[index]);
    }
    close();
    return true;
}

}  // namespace d2d::client
