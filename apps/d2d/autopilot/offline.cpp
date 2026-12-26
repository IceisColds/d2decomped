// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/offline.hpp"

#include "autopilot/hud.hpp"
#include "common.hpp"
#include "load.hpp"
#include "scene.hpp"
#include "screen.hpp"
#include "session.hpp"
#include "ui.hpp"

#include <character_store.hpp>
#include <d2s_items.hpp>
#include <font.hpp>
#include <level.hpp>
#include <log.hpp>
#include <palette.hpp>
#include <save_file.hpp>

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace d2d::client {

namespace {
using d2d::autopilot::Build;
constexpr int kTop = 142, kRow = 44;
// Who starts beside Lyra, by slot: Galen, Rurik, Rowan and Vex, the five with the fewest deaths (docs/autopilot.md).
constexpr std::array kStarters{ true, true, false, false, true, true, false };
constexpr std::string_view kClasses[] = { "Amazon", "Sorceress", "Necromancer", "Paladin", "Barbarian", "Druid", "Assassin" };

Build next_build(Build value) {
    if (value == Build::automatic) return Build::leveling;
    return value == Build::leveling ? Build::endgame : Build::automatic;
}

}  // namespace

d2d::game::Character OfflineParty::load(const Scene& scene, const std::filesystem::path& directory, const std::string& name,
                                         int cls, d2d::rules::Rng& rng) {
    const auto path = directory / (name + ".d2s");
    if (!std::filesystem::exists(path)) return made_character(scene, cls, name, false, true, rng);
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto length = input.tellg();
    if (length <= 0 || length > 16 * 1024 * 1024 || !input.seekg(0)) throw std::runtime_error("Cannot open " + name);
    std::vector<char> bytes(static_cast<std::size_t>(length));
    if (!input.read(bytes.data(), std::streamsize(bytes.size()))) throw std::runtime_error("Cannot read " + name);
    auto character = character_of_bytes(scene, std::as_bytes(std::span(bytes)));
    if (!character || character->name != name || character->character_class != cls || character->header.hardcore() || !character->expansion)
        throw std::runtime_error("Invalid offline party save for " + name);
    return *std::move(character);
}

// A hero joins: their save from the party's folder (a new character when there's none), saved back there.
void OfflineParty::join(ClientSession& session, Slot& slot) {
    auto& world = session.world;
    if (!world.characters || world.players.size() >= 8 || slot.player >= 0) return;
    if (!session.coop.empty()) { message = "Couch co-op players are in the game"; return; }
    if (std::ranges::any_of(world.players, [&](const auto& player) { return player->character.name == slot.name; })) {
        message = std::string(slot.name) + " is already in the game";
        return;
    }
    if (store_.dir == world.characters->dir && world.save_waits(slot.name)) {   // their file is the old one: what they moved would be theirs twice
        message = std::string(slot.name) + "'s save isn't written yet";
        return;
    }
    try {
        std::error_code made;
        std::filesystem::create_directories(store_.dir, made);
        if (made) throw std::runtime_error("Cannot make the party folder");
        auto character = load(*session.scene, store_.dir, slot.name, slot.cls, session.rng);
        slot.brain = std::make_unique<d2d::autopilot::Brain>();
        slot.brain->set_build(slot.build);
        auto& joined = world.join(character, false, &store_);
        joined.offline_follower = true;   // the leader may outlast a new hero's stamina: they keep up
        slot.player = joined.id;
        slot.active = true;
        enabled = true;
    } catch (const std::exception& error) {
        slot.active = false;
        message = error.what();
        d2d::log::warn("Offline party: {}", message);
    }
}

// Not a party game (a network or LAN one): the roster stays as it was, unused.
void OfflineParty::leave() {
    available = enabled = open = false;
    for (auto& slot : slots) {
        slot.player = -1;
        slot.brain.reset();
    }
}

// d2d's own (game.exe has no offline party): any local softcore expansion hero may lead. The heroes are saved in a
// folder of the leader's, "<leader>-party" beside the leader's save, so they aren't in the
// character list; the --offline-party game (`fixed`) keeps them beside Lyra in its own folder.
// A leader's first roster is all on the bench (Lyra's: four joined), so a high-level hero
// doesn't take new level 1 heroes along unasked.
void OfflineParty::enter(ClientSession& session) {
    leave();
    message.clear();
    const auto& world = session.world;
    const auto& lead = world.lead().character;
    if (!world.characters || !session.scene || lead.header.hardcore() || !lead.expansion || lead.name.empty()) return;
    if (fixed && lead.name != "Lyra") return;
    available = true;
    enabled = fixed;
    store_.dir = fixed ? world.characters->dir : world.characters->dir / (lead.name + "-party");
    store_.tables = world.characters->tables;
    if (leader_ != lead.name) {
        leader_ = lead.name;
        for (std::size_t index = 0; index < slots.size(); ++index) {
            slots[index].active = fixed && kStarters[index];
            slots[index].build = Build::automatic;
        }
        if (std::ifstream input(store_.dir / "roster.txt"); input) {
            int lead_build = 0;
            if (input >> lead_build && lead_build >= 0 && lead_build <= 2) session.autopilot.set_build(Build(lead_build));
            for (auto& slot : slots) {
                int plan = 0;
                bool active = false;
                if (!(input >> active >> plan) || plan < 0 || plan > 2) { message = "Incomplete roster"; break; }
                slot.active = active;
                slot.build = Build(plan);
            }
        }
    }
    for (auto& slot : slots)
        if (slot.active) join(session, slot);
    if (!message.empty()) open = true;
}

void OfflineParty::store(const ClientSession& session) {
    if (store_.dir.empty()) return;
    std::error_code made;
    std::filesystem::create_directories(store_.dir, made);
    auto roster = std::to_string(int(session.autopilot.status().build)) + "\n";
    for (const auto& slot : slots) roster += std::format("{} {}\n", int(slot.active), int(slot.build));
    if (const auto error = d2d::d2s::write_file_atomic(store_.dir / "roster.txt", std::as_bytes(std::span(roster))); !error.empty())
        message = "Could not save the roster";
}

void OfflineParty::tick(d2d::game::World& world, std::vector<d2d::game::Order>& orders) {
    // Rotate the first chance at unclaimed drops.
    for (std::size_t index = 0; index < slots.size(); ++index) {
        auto& slot = slots[(index + world.now / 120) % slots.size()];
        if (!slot.active || !slot.brain) continue;
        if (auto* member = world.player_by_id(slot.player)) slot.brain->assist(world, *member, orders);
    }
}

void OfflineParty::click(ClientSession& session, int mouse_x, int mouse_y) {
    message.clear();
    if (mouse_x >= 616 && mouse_x < 712 && mouse_y >= 67 && mouse_y < 101) { open = false; return; }
    if (mouse_y < kTop || mouse_y >= kTop + kRow * 8) return;
    const int row = (mouse_y - kTop) / kRow;
    if (mouse_x >= 446 && mouse_x < 605) {
        if (row == 0) session.autopilot.set_build(next_build(session.autopilot.status().build));
        else {
            auto& slot = slots[std::size_t(row - 1)];
            slot.build = next_build(slot.build);
            if (slot.brain) slot.brain->set_build(slot.build);
        }
    } else if (row > 0 && mouse_x >= 612 && mouse_x < 711) {
        if (!d2d::game::in_town(session.world.level)) { message = "Change the lineup in town"; return; }
        auto& slot = slots[std::size_t(row - 1)];
        if (!slot.active) join(session, slot);
        else {
            if (const auto error = session.save(); !error.empty()) { message = "Save failed. Member kept."; return; }
            if (const auto error = session.world.leave(slot.player); !error.empty()) message = error;
            slot.active = false;
            slot.player = -1;
            slot.brain.reset();
            enabled = fixed || std::ranges::any_of(slots, [](const Slot& each) { return each.player >= 0; });
        }
        session.publish();
    } else return;
    store(session);
}

void OfflineParty::draw(std::vector<std::uint8_t>& framebuffer, const ClientSession& session) const {
    const auto& scene = *session.scene;
    const auto& pal = scene.act_pal.entries().empty() ? scene.pal : scene.act_pal;
    const auto& font = scene.font_small.line_height() > 0 ? scene.font_small : scene.font;
    const int width = fb_width(framebuffer);
    const int offset = (width - ui_width()) / 2;   // ponytail: laid out for 800x600; at 640x480 its edges are cut off
    const auto text = [&](int left, int top, std::string_view value, bool gold = false) {
        font.draw_tinted(framebuffer, std::uint32_t(width), std::uint32_t(fb_height()), pal, left + offset, top, value,
                         gold ? 249 : 222, gold ? 211 : 229, gold ? 129 : 231);
    };
    const auto box = [&](int left, int top, int wide, int high, bool accent = false) {
        for (int row = top; row < std::min(top + high, fb_height()); ++row) {
            for (int col = left; col < std::min(left + wide, width - offset); ++col) {
                auto* pixel = framebuffer.data() + (std::size_t(row) * std::size_t(width) + std::size_t(col + offset)) * 4;
                const bool edge = row == top || col == left || row == top + high - 1 || col == left + wide - 1;
                pixel[0] = edge ? (accent ? 189 : 78) : 16;
                pixel[1] = edge ? (accent ? 146 : 70) : 18;
                pixel[2] = edge ? (accent ? 79 : 62) : 21;
            }
        }
    };
    const auto count = session.world.players.size();
    if (!open) {
        if (session.game_menu.open || session.hireling.open || session.left_panel_open()) return;
        box(80, 46, 155, 23);
        text(89, 50, enabled ? std::format("F8   Party   {} / 8", count) : std::string("Party"), true);
        return;
    }
    box(68, 60, 664, 478, true);
    text(92, 79, std::format("OFFLINE PARTY     {} / 8", count), true);
    box(616, 67, 96, 34, true);
    text(628, 76, "F8  Close", true);
    text(92, 116, "Hero", true);
    text(216, 116, "Class", true);
    text(348, 116, "Level", true);
    text(453, 116, "Build", true);
    text(623, 116, "Roster", true);
    for (int index = 0; index < 8; ++index) {
        const int top = kTop + index * kRow;
        const Slot* slot = index ? &slots[std::size_t(index - 1)] : nullptr;
        const int player_id = slot ? slot->player : session.hero.id;
        const auto found = std::ranges::find_if(session.world.players, [&](const auto& player) { return player->id == player_id; });
        const auto* member = found == session.world.players.end() ? nullptr : found->get();
        const int cls = slot ? slot->cls : session.hero.character.character_class;
        const Build build = slot ? slot->build : session.autopilot.status().build;
        box(84, top, 632, 40);
        text(94, top + 12, slot ? slot->name : session.hero.character.name, member != nullptr);
        text(216, top + 12, kClasses[cls]);
        if (member) text(350, top + 12, member->ghost ? "Ghost" : member->away_until != 0 ? "In town" : std::to_string(member->character.stats.get(d2d::d2s::kLevel)));
        box(446, top + 4, 159, 32, true);
        text(455, top + 12, build_name(build, cls), true);
        if (slot) box(612, top + 4, 99, 32, member == nullptr);
        text(625, top + 12, !slot ? "Leader" : member ? "Bench" : "Join", !member);
    }
    text(92, 505, message.empty() ? "Paused. Click a build to cycle it. Change the roster in town." : message, true);
}

}  // namespace d2d::client
