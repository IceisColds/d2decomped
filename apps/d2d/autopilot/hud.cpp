// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/hud.hpp"

#include "autopilot/offline.hpp"
#include "common.hpp"
#include "panels/wide_hud.hpp"
#include "render/canvas.hpp"
#include "scene.hpp"
#include "screen.hpp"
#include "session.hpp"

#include <autopilot.hpp>
#include <d2s.hpp>
#include <font.hpp>
#include <palette.hpp>

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>

namespace d2d::client {

namespace {

using autopilot_ui::Align;
using autopilot_ui::Colour;
using autopilot_ui::Face;
using autopilot_ui::Rect;
using d2d::autopilot::Build;

// Draws the panel on the game's RGBA frame with the game's own fonts.
// Widescreen: centre the expanded panel and anchor the status strip on the left.
// ponytail: laid out for 800x600; at 640x480 its edges are cut off.
class FrameCanvas final : public autopilot_ui::Canvas {
public:
    FrameCanvas(const client::Canvas& framebuffer, const Scene& scene, bool expanded)
        : framebuffer_(framebuffer), scene_(scene), width_(fb_width(framebuffer)), offset_(expanded ? HudEdges{ width_, ui_width() }.centre() : 0) {}

    void fill(const Rect& rect, Colour colour, int alpha) override {
        framebuffer_.box(rect.x + offset_, rect.y, rect.right() + offset_, rect.bottom(),
                         { colour.red, colour.green, colour.blue, std::uint8_t(alpha) }, alpha < 255 ? kCover : kOver);
    }

    void frame(const Rect& rect, Colour colour) override {
        fill({ rect.x, rect.y, rect.wide, 1 }, colour, 255);
        fill({ rect.x, rect.bottom() - 1, rect.wide, 1 }, colour, 255);
        fill({ rect.x, rect.y, 1, rect.high }, colour, 255);
        fill({ rect.right() - 1, rect.y, 1, rect.high }, colour, 255);
    }

    int text(int x, int middle, std::string_view value, Face face, Colour colour, Align align) override {
        const auto& font = font_for(face);
        const int width = font.measure(value);
        if (align == Align::centre) x -= width / 2;
        if (align == Align::right) x -= width;
        const auto& pal = scene_.act_pal.entries().empty() ? scene_.pal : scene_.act_pal;
        const int lift = face == Face::small ? 0 : 3;          // font16's letters sit low in its line
        font.draw_tinted(framebuffer_, std::uint32_t(width_), std::uint32_t(fb_height()), pal, x + offset_, middle - font.line_height() / 2 - lift, value,
                         colour.red, colour.green, colour.blue);
        return width;
    }

    [[nodiscard]] int measure(std::string_view value, Face face) const override { return font_for(face).measure(value); }

private:
    [[nodiscard]] const d2d::font::Font& font_for(Face face) const {
        return face == Face::small && scene_.font_small.line_height() > 0 ? scene_.font_small : scene_.font;
    }

    const client::Canvas& framebuffer_;
    const Scene& scene_;
    int width_, offset_;
};

// The game menu is alone on screen. The game's own windows on the left go over the button and the status box, and
// take their clicks. The opened panel
// is over them.
bool shown(const autopilot_ui::Panel& panel, const ClientSession& session) {
    return !session.game_menu.open && !session.hireling.open && !session.offline_party.open && (panel.expanded() || !session.left_panel_open());
}

autopilot_ui::Model model_of(const ClientSession& session) {
    autopilot_ui::Model model;
    model.status = session.autopilot.status();
    model.character_class = session.hero.character.character_class;
    model.status.character_level = int(session.hero.character.stats.get(d2d::d2s::kLevel));       // the brain's are from when it last played
    model.status.difficulty = session.hero.character.header.active_difficulty();
    if (session.level) model.area = session.level->name;
    model.local_game = !session.net_game && !session.lan_client && !session.lan_host;
    if (model.local_game) model.scan_crafts = [&session](bool words) { return autopilot_ui::scan_crafts(session.world, words); };
    if (model.local_game) model.expeditions = &session.loot_log.expeditions;
    model.party_available = session.offline_party.available && model.local_game;
    model.party_active = session.offline_party.enabled;
    model.party_portraits = model.local_game && !party_portraits(session.world).empty();
    model.loot = session.loot_log.rows();
    model.loot_counts = session.loot_log.counts();
    model.loot_gold = session.loot_log.gold();
    model.collection = session.loot_log.collection;
    model.grail_warning = session.loot_log.grail_warning;
    model.grail_persistent = session.loot_log.grail_persistent();
    model.directed = session.director.enabled;
    if (model.local_game) model.recap = &session.loot_log.recap;
    if (model.local_game && session.watching) model.journey = &session.journey;
    model.small_screen = !large_screen();
    model.statistics = &session.loot_log.statistics;
    if (model.local_game && !session.career.hero.name.empty()) model.career = &session.career;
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
        for (auto& row : model.party) row.totals = session.party_meter.read(row.name);
        model.previous = &session.party_meter.last();
        model.hall = &session.party_meter;
        model.unassigned = session.party_meter.unassigned();
    }
    return model;
}

}  // namespace

void AutopilotHud::draw(const Canvas& framebuffer, const Scene& scene, const ClientSession& session, int mouse_x, int mouse_y) {
    if (!shown(panel_, session)) return;
    FrameCanvas canvas(framebuffer, scene, open());
    panel_.point(HudEdges{ fb_width(framebuffer), ui_width() }.overlay_mouse(mouse_x, open()), mouse_y);
    panel_.draw(canvas, model_of(session));
}

bool AutopilotHud::press(int mouse_x, int mouse_y, ClientSession& session, d2d::autopilot::Brain& brain, bool& open_party) {
    open_party = pressed_ = false;
    if (!shown(panel_, session)) return false;
    bool taken = false;
    const autopilot_ui::Action action = panel_.press(HudEdges{ g_view_width, ui_width() }.overlay_mouse(mouse_x, open()), mouse_y, model_of(session), brain, taken);
    if (action == autopilot_ui::Action::toggle_mark) session.loot_log.recap.toggle_mark(session.loot_log.statistics.session());
    if (action == autopilot_ui::Action::toggle_director) {
        session.director.reset();
        session.director.enabled = !session.director.enabled;
    }
    if (action == autopilot_ui::Action::toggle_commentary) session.loot_log.recap.commentary.toggle();
    if (action == autopilot_ui::Action::plan_gear)
        panel_.set_plan(autopilot::plan_party_gear(session.world, panel_.priority()));
    if (action == autopilot_ui::Action::optimize_gear)
        panel_.optimize_gear([&session](std::string_view priority) { return autopilot::plan_party_gear(session.world, priority); });
    if (action == autopilot_ui::Action::scan_gear) panel_.set_gear(autopilot::advise_gear(session.world));
    open_party = action == autopilot_ui::Action::open_party;
    if (action == autopilot_ui::Action::toggle_enabled) brain.toggle();
    if (action == autopilot_ui::Action::toggle_pause) brain.toggle_pause();
    if (open_party) panel_.collapse();
    pressed_ = taken;
    return taken;
}

bool AutopilotHud::release() { return std::exchange(pressed_, false); }

bool AutopilotHud::covers(int mouse_x, int mouse_y, const ClientSession& session) const {
    return shown(panel_, session) && panel_.covers(HudEdges{ g_view_width, ui_width() }.overlay_mouse(mouse_x, open()), mouse_y, model_of(session));
}

}  // namespace d2d::client
