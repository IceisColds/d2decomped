// SPDX-License-Identifier: GPL-3.0-or-later
// The autopilot panel: a small button beside Party while the bot's off, a
// status box under it while it plays and, opened from either, a tabbed control panel. Layout, drawing and clicks live here and
// talk to the screen only through Canvas, so the session (hud.cpp) and a
// preview or test can draw the same panel. docs/autopilot.md "Panel".
#pragma once

#include "autopilot/career.hpp"
#include "autopilot/craft_report.hpp"
#include "autopilot/expedition.hpp"
#include "autopilot/grail_history.hpp"
#include "autopilot/journey.hpp"
#include "autopilot/party_meter.hpp"
#include "autopilot/recap.hpp"

#include <autopilot.hpp>
#include <farm_stats.hpp>
#include <loot_filter.hpp>
#include <party_gear.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace d2d::client::autopilot_ui {

struct Rect {
    int x = 0, y = 0, wide = 0, high = 0;
    [[nodiscard]] constexpr bool contains(int at_x, int at_y) const { return at_x >= x && at_x < x + wide && at_y >= y && at_y < y + high; }
    [[nodiscard]] constexpr int right() const { return x + wide; }
    [[nodiscard]] constexpr int bottom() const { return y + high; }
    [[nodiscard]] constexpr int mid_x() const { return x + wide / 2; }
    [[nodiscard]] constexpr int mid_y() const { return y + high / 2; }
};

// Zero-based target in the Farming card, ordered down the left column first.
[[nodiscard]] Rect farm_rect(int index, int count);

struct Colour { std::uint8_t red = 0, green = 0, blue = 0; };

enum class Face { small, body };   // font6, font16
enum class Align { left, centre, right };

// What the panel draws on. Coordinates are the 800x600 UI's; an implementation
// adds widescreen's offset itself.
class Canvas {
public:
    Canvas() = default;
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;
    virtual ~Canvas() = default;
    virtual void fill(const Rect& rect, Colour colour, int alpha = 255) = 0;
    virtual void frame(const Rect& rect, Colour colour) = 0;
    // Vertically centred on `middle`. Returns the text's width.
    virtual int text(int x, int middle, std::string_view value, Face face, Colour colour, Align align = Align::left) = 0;
    [[nodiscard]] virtual int measure(std::string_view value, Face face) const = 0;
};

// One offline party hero, as the Party tab lists it.
struct PartyRow {
    std::string name, hero_class, level, build;
    bool joined = false, leader = false;
    PartyTotals totals{};
};

// The Loot tab's groups, in the order of its tiles.
enum class LootKind { unique, set, rare, rune, gem, charm };
inline constexpr int kLootKinds = 6;

// One find, as the Loot tab lists it.
struct LootRow {
    LootKind kind = LootKind::unique;
    std::string name;
    Colour colour;                     // the game's for its quality
    bool high_rune = false;
    int rune_number = 0;
    std::string target{};              // statistics bucket at pickup, empty for manual play
    std::string finder, area, now;     // who took it, in which area, where it is now
};

// Everything the panel shows, gathered by the session each frame.
struct Model {
    d2d::autopilot::Status status;
    int character_class = 3;
    std::string area;                  // the level the hero is in
    bool local_game = true;            // false in a joined or hosted network game: no bot there
    bool party_available = false;      // the offline party roster can open
    bool party_portraits = false;          // along the top: the button and the status box sit under them
    bool party_active = false;         // a hero has joined
    std::vector<PartyRow> party;
    std::int64_t unassigned = 0;
    const PartySummary* previous = nullptr;
    const Expeditions* expeditions = nullptr;
    const PartyMeter* hall = nullptr;
    CraftScan scan_crafts;
    std::span<const LootRow> loot;     // the oldest first
    std::array<int, kLootKinds> loot_counts{};
    std::int64_t loot_gold = 0;
    std::span<const GrailEntry> collection;
    bool grail_warning = false, grail_persistent = false;
    const autopilot::FarmStats* statistics = nullptr;
    bool directed = false;
    const Recap* recap = nullptr;
    const Journey* journey = nullptr;
    bool small_screen = false;
    const CareerStats* career = nullptr;
};

enum class Tab { overview, farming, builds, party, loot, statistics, inspector, gear, grail };

struct GrailFilter {
    int category = 0, page = 0;
    bool missing = false, ethereal = false;
    std::string query;
};

// What a click asks the session to do.
enum class Action { none, toggle_enabled, toggle_pause, open_party, scan_gear, plan_gear, optimize_gear, toggle_mark, toggle_commentary, toggle_director };

class Panel {
public:
    void draw(Canvas& canvas, const Model& model) const;
    // Where the pointer is, for hover highlights; (-1, -1) for none.
    void point(int x, int y) { mouse_x_ = x; mouse_y_ = y; }
    // A left press at (x, y). `taken`: the panel used it (or closed on it), so it
    // goes no further. Every press on the panel is taken.
    Action press(int x, int y, const Model& model, d2d::autopilot::Brain& brain, bool& taken);
    // Right presses on the panel do nothing in the world either.
    [[nodiscard]] bool covers(int x, int y, const Model& model) const;
    [[nodiscard]] bool expanded() const { return expanded_; }
    void expand() { expanded_ = true; }
    void set_gear(std::vector<autopilot::GearTip> tips) { gear_ = std::move(tips); gear_page_ = 0; }
    void set_plan(autopilot::PartyPlan plan) { plan_ = std::move(plan); selected_ = 0; comparison_.clear(); }
    // Compare complete plans against a fresh equal-priority scan of the same party.
    void optimize_gear(const std::function<autopilot::PartyPlan(std::string_view)>& scan);
    [[nodiscard]] std::string_view priority() const { return plan_ ? std::string_view(plan_->priority) : std::string_view{}; }
    void collapse() { crafts_.reset(); plan_.reset(); gear_.reset(); filter_draft_.reset(); expanded_ = false; }
    [[nodiscard]] Tab tab() const { return tab_; }
    void show(Tab tab) { crafts_.reset(); filter_draft_.reset(); tab_ = tab; expanded_ = true; }
    // The pinned Decision Inspector card, shown while the panel is closed.
    [[nodiscard]] bool inspector_pinned() const { return pinned_; }
    void pin_inspector(bool pinned) { pinned_ = pinned; }

private:
    std::optional<CraftReport> crafts_;
    std::size_t recipe_ = 0, rune_base_ = 0;
    bool expanded_ = false;
    Tab tab_ = Tab::overview;
    std::optional<LootKind> loot_only_;     // the Loot tab's chosen tile
    std::optional<autopilot::LootFilter> filter_draft_;
    bool filter_failed_ = false;
    GrailFilter grail_;
    int stats_view_ = 0, stats_page_ = 0;
    Chapter chapter_ = Chapter::all;
    int loot_page_ = 0;                     // from the newest
    int mouse_x_ = -1, mouse_y_ = -1;
    std::optional<std::vector<autopilot::GearTip>> gear_;
    std::size_t gear_page_ = 0;
    std::optional<autopilot::PartyPlan> plan_;
    std::string comparison_;
    std::size_t selected_ = 0;
    bool pinned_ = false;
    bool live_ = false;
    bool meters_ = false;
    int meter_view_ = 0;
    int hall_view_ = 0;
    mutable int card_next_lines_ = 2;      // lines of the pinned card's next action as last drawn
};

// The button or status box, and the expanded panel.
[[nodiscard]] Rect compact_rect(const Model& model);
[[nodiscard]] Rect panel_rect();
[[nodiscard]] Rect tab_rect(int index);
// The pinned Decision Inspector card.
[[nodiscard]] Rect inspector_rect();

}  // namespace d2d::client::autopilot_ui
