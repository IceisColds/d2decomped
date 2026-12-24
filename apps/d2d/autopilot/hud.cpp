// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/hud.hpp"

#include "autopilot/offline.hpp"
#include "common.hpp"
#include "scene.hpp"
#include "session.hpp"

#include <autopilot.hpp>
#include <d2s.hpp>
#include <font.hpp>
#include <palette.hpp>

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>

namespace d2d::client {

namespace {

using autopilot_ui::Align;
using autopilot_ui::Canvas;
using autopilot_ui::Colour;
using autopilot_ui::Face;
using autopilot_ui::Rect;
using d2d::autopilot::Build;

// Draws the panel on the game's RGBA frame with the game's own fonts.
// Widescreen: the UI sits in the centre 800 columns, as the mouse counts from them.
class FrameCanvas final : public Canvas {
public:
    FrameCanvas(std::vector<std::uint8_t>& framebuffer, const Scene& scene)
        : framebuffer_(framebuffer), scene_(scene), width_(fb_width(framebuffer)), offset_((width_ - int(kScreenWidth)) / 2) {}

    void fill(const Rect& rect, Colour colour, int alpha) override {
        for (int row = std::max(0, rect.y); row < std::min(int(kScreenHeight), rect.bottom()); ++row)
            for (int column = std::max(0, rect.x + offset_); column < std::min(width_, rect.right() + offset_); ++column) {
                auto* pixel = &framebuffer_[(std::size_t(row) * std::size_t(width_) + std::size_t(column)) * 4];
                const auto blend = [&](std::uint8_t below, std::uint8_t above) {
                    return std::uint8_t((int(above) * alpha + int(below) * (255 - alpha) + 127) / 255);
                };
                pixel[0] = blend(pixel[0], colour.r);
                pixel[1] = blend(pixel[1], colour.g);
                pixel[2] = blend(pixel[2], colour.b);
            }
    }

    void frame(const Rect& rect, Colour colour) override {
        fill({ rect.x, rect.y, rect.w, 1 }, colour, 255);
        fill({ rect.x, rect.bottom() - 1, rect.w, 1 }, colour, 255);
        fill({ rect.x, rect.y, 1, rect.h }, colour, 255);
        fill({ rect.right() - 1, rect.y, 1, rect.h }, colour, 255);
    }

    int text(int x, int middle, std::string_view value, Face face, Colour colour, Align align) override {
        const auto& font = font_for(face);
        const int width = font.measure(value);
        if (align == Align::centre) x -= width / 2;
        if (align == Align::right) x -= width;
        const auto& pal = scene_.act_pal.entries().empty() ? scene_.pal : scene_.act_pal;
        font.draw_tinted(framebuffer_, std::uint32_t(width_), kScreenHeight, pal, x + offset_, middle - font.line_height() / 2, value,
                         colour.r, colour.g, colour.b);
        return width;
    }

    [[nodiscard]] int measure(std::string_view value, Face face) const override { return font_for(face).measure(value); }

private:
    [[nodiscard]] const d2d::font::Font& font_for(Face face) const {
        const auto pick = [](const d2d::font::Font& first, const d2d::font::Font& fallback) -> const d2d::font::Font& {
            return first.line_height() > 0 ? first : fallback;
        };
        if (face == Face::small) return pick(scene_.font_small, scene_.font);
        if (face == Face::title) return pick(scene_.font_exocet10, scene_.font);
        return scene_.font;
    }

    std::vector<std::uint8_t>& framebuffer_;
    const Scene& scene_;
    int width_, offset_;
};

autopilot_ui::Model model_of(const ClientSession& session) {
    autopilot_ui::Model model;
    model.status = session.autopilot.status();
    model.character_class = session.hero.character.character_class;
    if (session.level) model.area = session.level->name;
    model.local_game = !session.net_game && !session.lan_client && !session.lan_host;
    model.party_available = session.offline_party.available && model.local_game;
    model.party_active = session.offline_party.enabled;
    if (model.party_available) {
        constexpr std::string_view classes[] = { "Amazon", "Sorceress", "Necromancer", "Paladin", "Barbarian", "Druid", "Assassin" };
        const auto level_of = [&](int player_id) {
            const auto found = std::ranges::find_if(session.world.players, [&](const auto& player) { return player->id == player_id; });
            return found == session.world.players.end() ? std::string("-") : std::to_string((*found)->character.stats.get(d2d::d2s::kLevel));
        };
        auto& leader = model.party.emplace_back();
        leader.name = session.hero.character.name;
        const int leader_class = session.hero.character.character_class;
        leader.hero_class = leader_class >= 0 && leader_class < 7 ? std::string(classes[leader_class]) : std::string();
        leader.level = level_of(session.hero.id);
        leader.build = std::string(build_name(model.status.build, leader_class));
        leader.leader = true;
        leader.joined = true;
        for (const auto& slot : session.offline_party.slots) {
            auto& row = model.party.emplace_back();
            row.name = slot.name;
            row.hero_class = slot.cls >= 0 && slot.cls < 7 ? std::string(classes[slot.cls]) : std::string();
            row.joined = slot.player >= 0;
            row.level = row.joined ? level_of(slot.player) : std::string("-");
            row.build = std::string(build_name(slot.build, slot.cls));
        }
    }
    return model;
}

}  // namespace

void AutopilotHud::draw(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const ClientSession& session, int mouse_x, int mouse_y) {
    FrameCanvas canvas(framebuffer, scene);
    panel_.point(mouse_x, mouse_y);
    panel_.draw(canvas, model_of(session));
}

bool AutopilotHud::press(int mouse_x, int mouse_y, const ClientSession& session, d2d::autopilot::Brain& brain, bool& open_party) {
    bool taken = false;
    const autopilot_ui::Action action = panel_.press(mouse_x, mouse_y, model_of(session), brain, taken);
    open_party = action == autopilot_ui::Action::open_party;
    if (action == autopilot_ui::Action::toggle_enabled) brain.toggle();
    if (action == autopilot_ui::Action::toggle_pause) brain.toggle_pause();
    if (open_party) panel_.collapse();
    return taken;
}

bool AutopilotHud::covers(int mouse_x, int mouse_y, const ClientSession& session) const {
    return panel_.covers(mouse_x, mouse_y, model_of(session));
}

}  // namespace d2d::client
