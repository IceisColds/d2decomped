// SPDX-License-Identifier: GPL-3.0-or-later
// The shared stash's part of the stash window (a d2d addition, deviations.md):
// the strip of tabs over the panel, the materials page and the grail page.
#pragma once

#include "scene.hpp"

#include <grail.hpp>
#include <item_text.hpp>
#include <wear.hpp>
#include <world.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace d2d::client {

struct KeptHover;

// kTab's index is the tab, kMaterialCell's the slot in rules::material_slots(),
// kGrailCell's the place on the page; the others have none (-1).
enum class StashHit { kNone, kPersonal, kTab, kAdd, kLeft, kRight, kMaterials, kGrail,
                      kCategoryBack, kCategoryNext, kPageBack, kPageNext, kMaterialCell, kGrailCell };
struct StashClick { StashHit hit = StashHit::kNone; int index = -1; };
struct StashBox { StashClick click; std::array<int, 4> rect{}; };   // {x, y, w, h}

inline constexpr int kStashTabsShown = 3;
inline constexpr int kStashNameUnits = 15;   // the longest name typed: the World keeps no more (stash.cpp tab_name)

// The strip as the client shows it: its first tab, and the tab being renamed (-1 none) with what's typed.
// `followed`: the open tab it last moved to show.
struct StashTabs { int first = 0, naming = -1; std::string name; int followed = -1; };

// All the window shows of it (Hud::shared_stash).
struct SharedStashShown { const d2d::game::StashView* view = nullptr; const StashTabs* tabs = nullptr; const d2d::rules::Grail* grail = nullptr; };

// Whether the window has the strip: the stash available, on the 800x600 screen.
// ponytail: 640x480 leaves no room over the panel, so only the character's own stash shows there.
bool stash_strip_shown(const d2d::game::StashView& view);
// What the window has to click with the View's page open; nothing with the stash unavailable.
std::vector<StashBox> stash_boxes(const d2d::game::StashView& view, int first_tab);
StashClick stash_hit(const d2d::game::StashView& view, int first_tab, int mouse_x, int mouse_y);
// Over the materials' or the grail's part of the panel (kPageArea).
bool over_stash_page(int mouse_x, int mouse_y);
// Over the strip of tabs.
bool over_stash_strip(int mouse_x, int mouse_y);
// The box of the tab being renamed (the whole strip once it's scrolled away), none when none is.
std::optional<std::array<int, 4>> stash_name_box(const d2d::game::StashView& view, const StashTabs& tabs);
// `first` moved as little as shows tab `index` (-1: any), kept to the tabs there are.
int stash_first_tab(int first, int index, int tabs);

// `typed` onto the name, then its last `backspaces` letters off.
void edit_tab_name(StashTabs& tabs, std::string_view typed, int backspaces);

void draw_stash_tabs(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const d2d::game::StashView& view, const StashTabs& tabs,
                     int mouse_x, int mouse_y, KeptHover* tip);
// The two pages, over the stash's art. `tip`: as draw_storage's.
void draw_materials(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const d2d::game::StashView& view, bool expansion,
                    int mouse_x, int mouse_y, const d2d::rules::Wearer* wearer, KeptHover* tip, const d2d::game::HoverPlace& place);
void draw_grail(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const d2d::game::StashView& view, const d2d::rules::Grail& grail,
                int mouse_x, int mouse_y, const d2d::rules::Wearer* wearer, KeptHover* tip, const d2d::game::HoverPlace& place);

}  // namespace d2d::client
