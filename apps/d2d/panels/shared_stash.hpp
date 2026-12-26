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
#include <string>
#include <vector>

namespace d2d::client {

struct KeptHover;

// kTab's index is the tab, kMaterialCell's the slot in rules::material_slots(),
// kGrailCell's the place on the page; the others have none (-1).
enum class StashHit { kNone, kPersonal, kTab, kAdd, kLeft, kRight, kMaterials, kGrail,
                      kCategoryBack, kCategoryNext, kPageBack, kPageNext, kMaterialCell, kGrailCell };
struct StashClick { StashHit hit = StashHit::kNone; int index = -1; };
struct StashBox { StashClick click; std::array<int, 4> rect{}; };   // {x, y, w, h}

inline constexpr int kStashTabsShown = 4;
inline constexpr int kStashNameUnits = 20;   // the longest name typed

// The strip as the client shows it: its first tab, and the tab being renamed (-1 none) with what's typed.
struct StashTabs { int first = 0, naming = -1; std::string name; };

// All the window shows of it (Hud::shared_stash).
struct SharedStashShown { const d2d::game::StashView* view = nullptr; const StashTabs* tabs = nullptr; const d2d::rules::Grail* grail = nullptr; };

// What the window has to click with the View's page open; nothing with the stash unavailable.
std::vector<StashBox> stash_boxes(const d2d::game::StashView& view, int first_tab);
StashClick stash_hit(const d2d::game::StashView& view, int first_tab, int mouse_x, int mouse_y);
// `first` moved as little as shows tab `index` (-1: any), kept to the tabs there are.
int stash_first_tab(int first, int index, int tabs);

void draw_stash_tabs(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const d2d::game::StashView& view, const StashTabs& tabs,
                     int mouse_x, int mouse_y, KeptHover* tip);
// The two pages, over the stash's art. `tip`: as draw_storage's.
void draw_materials(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const d2d::game::StashView& view, bool expansion,
                    int mouse_x, int mouse_y, const d2d::rules::Wearer* wearer, KeptHover* tip, const d2d::game::HoverPlace& place);
void draw_grail(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const d2d::game::StashView& view, const d2d::rules::Grail& grail,
                int mouse_x, int mouse_y, const d2d::rules::Wearer* wearer, KeptHover* tip, const d2d::game::HoverPlace& place);

}  // namespace d2d::client
