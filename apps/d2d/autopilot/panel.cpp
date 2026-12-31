#include "autopilot/panel.hpp"

#include "autopilot/hud.hpp"
#include "panels/wide_hud.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace d2d::client::autopilot_ui {

namespace {

using d2d::autopilot::Build;
using d2d::autopilot::Mode;
using d2d::autopilot::Phase;

// Diablo's own panel colours: near-black stone, bronze edges, gold lettering.
constexpr Colour kInk{ 9, 8, 7 }, kStone{ 22, 19, 16 }, kCardFill{ 30, 26, 21 }, kRaised{ 42, 36, 28 };
constexpr Colour kHover{ 58, 48, 34 }, kBronze{ 96, 80, 52 }, kBronzeDim{ 62, 53, 38 }, kGoldEdge{ 196, 160, 84 };
constexpr Colour kGold{ 232, 196, 110 }, kParchment{ 214, 206, 188 }, kMuted{ 146, 138, 122 }, kFaint{ 104, 98, 88 };
constexpr Colour kGreen{ 112, 196, 104 }, kAmber{ 236, 178, 70 }, kRed{ 206, 84, 68 }, kBlue{ 120, 160, 220 };

// While the bot's off, a button beside Party (80, 46, 155 x 23) or in its place. While it plays, a box under
// Party that ends where the right-hand panels begin (x 400).
constexpr int kLeftEdge = 80, kPartyEnd = 241;
constexpr Rect kStatus{ kLeftEdge, 74, 318, 64 };

constexpr Rect lowered(Rect rect, const Model& model) {
    if (model.party_portraits) rect.y += client::kPortraitsDrop;
    return rect;
}
// The expanded panel, centred, above the bottom control bar.
constexpr Rect kPanel{ 50, 22, 700, 524 };
constexpr int kPad = 24;                          // the panel's inner margin
constexpr int kHeaderBottom = kPanel.y + 66;      // title row
constexpr int kTabTop = kHeaderBottom + 12, kTabH = 40, kTabGap = 12;
constexpr int kContentTop = kTabTop + kTabH + 18;
constexpr int kFooterTop = kPanel.bottom() - 36;

struct TabInfo {
    Tab tab;
    std::string_view label;
};
// In strip order. A new tab goes where it belongs in this list.
constexpr TabInfo kTabs[] = {
    { Tab::overview, "Overview" },
    { Tab::farming, "Farming" },
    { Tab::builds, "Builds" },
    { Tab::party, "Party" },
    { Tab::loot, "Loot" },
    { Tab::statistics, "Statistics" },
    { Tab::inspector, "Inspector" },
    { Tab::gear, "Gear" },
    { Tab::grail, "Grail" },
};
constexpr int kTabCount = int(std::size(kTabs));

constexpr Rect content_rect() {
    return { kPanel.x + kPad, kContentTop, kPanel.wide - 2 * kPad, kFooterTop - 12 - kContentTop };
}

// --- small drawing helpers ---------------------------------------------------

void box(Canvas& canvas, const Rect& rect, Colour fill, Colour edge, int alpha = 255) {
    canvas.fill(rect, fill, alpha);
    canvas.frame(rect, edge);
}

// A thin gold bar down a card's left edge, for the selected or active thing.
void accent(Canvas& canvas, const Rect& rect, Colour colour) {
    canvas.fill({ rect.x + 1, rect.y + 1, 3, rect.high - 2 }, colour);
}

enum class ButtonStyle { normal, primary, danger, active };

struct ButtonLook {
    bool hover = false;
    bool enabled = true;
    bool compact = false;
};

void button(Canvas& canvas, const Rect& rect, std::string_view label, std::string_view hotkey, ButtonStyle style, ButtonLook look = {}) {
    Colour fill = kRaised, edge = kBronze, text = kParchment;
    if (style == ButtonStyle::primary) { fill = { 58, 46, 22 }; edge = kGoldEdge; text = kGold; }
    if (style == ButtonStyle::danger) { edge = { 120, 60, 48 }; text = { 226, 150, 132 }; }
    if (style == ButtonStyle::active) { fill = { 50, 42, 24 }; edge = kGoldEdge; text = kGold; }
    if (look.hover && look.enabled) fill = style == ButtonStyle::primary ? Colour{ 78, 62, 28 } : kHover;
    if (!look.enabled) { fill = kStone; edge = kBronzeDim; text = kFaint; }
    box(canvas, rect, fill, edge);
    if (hotkey.empty()) {
        const auto face = look.compact ? Face::small : Face::body;
        canvas.text(rect.mid_x(), rect.mid_y(), label, face, text, Align::centre);
        return;
    }
    // Label and a small hotkey badge, centred together.
    const int label_w = canvas.measure(label, Face::body), key_w = canvas.measure(hotkey, Face::small) + 10;
    const int left = rect.mid_x() - (label_w + 10 + key_w) / 2;
    canvas.text(left, rect.mid_y(), label, Face::body, text);
    const Rect badge{ left + label_w + 10, rect.mid_y() - 8, key_w, 16 };
    canvas.frame(badge, look.enabled ? kBronze : kBronzeDim);
    canvas.text(badge.mid_x(), badge.mid_y(), hotkey, Face::small, look.enabled ? kMuted : kFaint, Align::centre);
}

void caption(Canvas& canvas, int x, int y, std::string_view label) {
    canvas.text(x, y, label, Face::small, kMuted);
}

// Cuts `value` with "..." so it fits `width`.
std::string fit(const Canvas& canvas, std::string_view value, Face face, int width) {
    if (canvas.measure(value, face) <= width) return std::string(value);
    std::string cut(value);
    while (!cut.empty() && canvas.measure(cut + "...", face) > width) {
        auto start = cut.size() - 1;
        while (start > 0 && (static_cast<unsigned char>(cut[start]) & 0xC0) == 0x80) --start;
        cut.resize(start);
    }
    while (!cut.empty() && cut.back() == ' ') cut.pop_back();
    return cut + "...";
}

// Word-wraps `value` into lines no wider than `width`.
std::vector<std::string> wrap(const Canvas& canvas, std::string_view value, Face face, int width) {
    std::vector<std::string> lines;
    std::string line;
    std::size_t from = 0;
    while (from < value.size()) {
        const std::size_t space = value.find(' ', from);
        const std::string_view word = value.substr(from, space == std::string_view::npos ? std::string_view::npos : space - from);
        std::string trial = line.empty() ? std::string(word) : line + " " + std::string(word);
        if (!line.empty() && canvas.measure(trial, face) > width) {
            lines.push_back(std::move(line));
            line = std::string(word);
        } else {
            line = std::move(trial);
        }
        if (space == std::string_view::npos) break;
        from = space + 1;
    }
    if (!line.empty()) lines.push_back(std::move(line));
    return lines;
}

// --- state in words ------------------------------------------------------------

enum class State { off, running, paused, unavailable };

State state_of(const Model& model) {
    if (!model.local_game) return State::unavailable;
    if (!model.status.enabled) return State::off;
    return model.status.paused ? State::paused : State::running;
}

std::string_view state_word(State state) {
    switch (state) {
    case State::running: return "Running";
    case State::paused: return "Paused";
    case State::unavailable: return "Unavailable";
    case State::off: break;
    }
    return "Off";
}

Colour state_colour(State state) {
    switch (state) {
    case State::running: return kGreen;
    case State::paused: return kAmber;
    case State::unavailable: return kFaint;
    case State::off: break;
    }
    return kMuted;
}

std::string_view mode_word(Mode mode) { return mode == Mode::farming ? "Farming" : "Leveling"; }

std::string_view phase_word(Phase phase) {
    switch (phase) {
    case Phase::town: return "In town";
    case Phase::travel: return "Traveling";
    case Phase::combat: return "Fighting";
    case Phase::loot: return "Picking up loot";
    case Phase::quest: return "Quest step";
    case Phase::chicken: return "Retreating (low life)";
    case Phase::recover: return "Recovering";
    case Phase::farm: return "Farming run";
    case Phase::restart: return "Restarting the game";
    case Phase::idle: break;
    }
    return "Idle";
}

std::string_view farm_where(std::string_view key) {
    if (key == "countess") return "Act 1 Tower";
    if (key == "andariel") return "Act 1 Catacombs";
    if (key == "tunnels") return "Act 2 Lost City";
    if (key == "kurast") return "Act 3";
    if (key == "mephisto") return "Act 3 Durance";
    if (key == "chaos") return "Act 4";
    if (key == "eldritch") return "Act 5 Highlands";
    if (key == "pindle") return "Act 5 Temple";
    if (key == "baal") return "Act 5 Throne";
    if (key == "chaosbaal") return "Acts 4 and 5";
    if (key == "cows") return "Act 1 Portal";
    return "";
}

// --- the button and the status box ------------------------------------------------

constexpr Rect kStatusPause{ kStatus.right() - 86, kStatus.y + 6, 80, 24 };
constexpr Rect kStatusPanel{ kStatusPause.x, kStatusPause.bottom() + 4, 80, 24 };

void draw_compact(Canvas& canvas, const Model& model, int mouse_x, int mouse_y) {
    const Rect bar = compact_rect(model);
    const State state = state_of(model);
    if (!model.status.enabled) {
        box(canvas, bar, bar.contains(mouse_x, mouse_y) ? kHover : kInk, kBronzeDim);
        canvas.text(bar.x + 10, bar.mid_y(), "Autopilot", Face::small, kGold);
        canvas.text(bar.right() - 10, bar.mid_y(), "F10", Face::small, kMuted, Align::right);
        return;
    }
    box(canvas, bar, kInk, state == State::running ? kBronze : kBronzeDim, 225);
    accent(canvas, bar, state_colour(state));
    const int text_x = bar.x + 14, limit = kStatusPause.x - 10;
    const int next = text_x + canvas.text(text_x, bar.y + 15, state_word(state), Face::small, state_colour(state)) + 14;
    canvas.text(next, bar.y + 15, fit(canvas, std::format("{}   Deaths {}", mode_word(model.status.mode), model.status.deaths), Face::small, limit - next),
                Face::small, kMuted);
    canvas.text(text_x, bar.mid_y(), fit(canvas, model.status.objective, Face::small, limit - text_x), Face::small, kGold);
    canvas.text(text_x, bar.y + 49, fit(canvas, model.area, Face::small, limit - text_x), Face::small, kParchment);
    const auto small_button = [&](const Rect& rect, std::string_view label) {
        box(canvas, rect, rect.contains(mouse_x, mouse_y) ? kHover : kRaised, kBronze);
        canvas.text(rect.mid_x(), rect.mid_y(), label, Face::small, kParchment, Align::centre);
    };
    small_button(lowered(kStatusPause, model), model.status.paused ? "Resume" : "Pause");
    small_button(lowered(kStatusPanel, model), "Panel");
}

// --- expanded panel: frame -------------------------------------------------------

Rect close_rect() { return { kPanel.right() - kPad - 104, kPanel.y + 16, 104, 34 }; }
Rect header_toggle_rect() { return { close_rect().x - 12 - 150, kPanel.y + 16, 150, 34 }; }

void draw_header(Canvas& canvas, const Model& model, int mouse_x, int mouse_y) {
    const State state = state_of(model);
    canvas.text(kPanel.x + kPad, kPanel.y + 33, "AUTOPILOT", Face::body, kGold);
    const int title_w = canvas.measure("AUTOPILOT", Face::body);
    // State pill beside the title.
    const int pill_x = kPanel.x + kPad + std::max(title_w, 150) + 24;
    const int pill_w = canvas.measure(state_word(state), Face::body) + 34;
    const Rect pill{ pill_x, kPanel.y + 19, pill_w, 28 };
    box(canvas, pill, kStone, kBronzeDim);
    canvas.fill({ pill.x + 10, pill.mid_y() - 4, 8, 8 }, state_colour(state));
    canvas.text(pill.x + 24, pill.mid_y(), state_word(state), Face::body, state_colour(state));

    const Rect toggle = header_toggle_rect();
    if (state == State::off || state == State::unavailable)
        button(canvas, toggle, "Start", "F10", ButtonStyle::primary, { toggle.contains(mouse_x, mouse_y), state != State::unavailable });
    else
        button(canvas, toggle, "Stop", "F10", ButtonStyle::danger, { toggle.contains(mouse_x, mouse_y), true });
    const Rect close = close_rect();
    button(canvas, close, "Close", "", ButtonStyle::normal, { close.contains(mouse_x, mouse_y), true });
    canvas.fill({ kPanel.x + kPad, kHeaderBottom, kPanel.wide - 2 * kPad, 1 }, kBronzeDim);
}

void draw_tabs(Canvas& canvas, Tab current, int mouse_x, int mouse_y) {
    // One face for the whole row: the small one when any label needs it.
    const bool roomy = std::ranges::all_of(kTabs, [&](const TabInfo& info) { return canvas.measure(info.label, Face::body) + 12 <= tab_rect(0).wide; });
    const Face face = roomy ? Face::body : Face::small;
    for (int index = 0; index < kTabCount; ++index) {
        const Rect rect = tab_rect(index);
        const bool selected = kTabs[index].tab == current;
        const bool hover = rect.contains(mouse_x, mouse_y);
        box(canvas, rect, selected ? Colour{ 48, 40, 24 } : hover ? kHover : kStone, selected ? kGoldEdge : kBronzeDim);
        canvas.text(rect.mid_x(), rect.mid_y(), kTabs[index].label, face, selected ? kGold : hover ? kParchment : kMuted, Align::centre);
        if (selected) canvas.fill({ rect.x + 10, rect.bottom() - 3, rect.wide - 20, 2 }, kGoldEdge);
    }
}

void draw_footer(Canvas& canvas) {
    canvas.fill({ kPanel.x + kPad, kFooterTop, kPanel.wide - 2 * kPad, 1 }, kBronzeDim);
    const int middle = kFooterTop + 21;
    struct Key { std::string_view key, what; };
    constexpr Key keys[] = { { "F10", "On / Off" }, { "F11", "Pause" }, { "F9", "Mode" }, { "F12", "Next target" }, { "Esc", "Close" } };
    int x = kPanel.x + kPad;
    for (const Key& key : keys) {
        const int key_w = canvas.measure(key.key, Face::small) + 10;
        const Rect badge{ x, middle - 8, key_w, 16 };
        canvas.frame(badge, kBronzeDim);
        canvas.text(badge.mid_x(), middle, key.key, Face::small, kMuted, Align::centre);
        x += key_w + 6;
        x += canvas.text(x, middle, key.what, Face::small, kFaint) + 22;
    }
}

// --- Overview tab --------------------------------------------------------------------

struct OverviewParts {
    Rect banner;
    Rect now;        // left card: what the bot is doing
    Rect controls;   // right card: buttons
    Rect start;
    Rect leveling, farming;
    Rect stats;
};

OverviewParts overview_parts() {
    OverviewParts parts;
    const Rect content = content_rect();
    parts.banner = { content.x, content.y, content.wide, 62 };
    const int top = parts.banner.bottom() + 16;
    const int stats_h = 58;
    parts.stats = { content.x, content.bottom() - stats_h, content.wide, stats_h };
    const int cards_bottom = parts.stats.y - 16;
    const int gap = 18;
    const int left_w = 372;
    parts.now = { content.x, top, left_w, cards_bottom - top };
    parts.controls = { parts.now.right() + gap, top, content.right() - parts.now.right() - gap, cards_bottom - top };
    const int inner = 16;
    const int button_w = parts.controls.wide - 2 * inner;
    const int button_h = 38;
    parts.start = { parts.controls.x + inner, parts.controls.y + 38, button_w, button_h };
    const int mode_w = (button_w - 12) / 2;
    parts.leveling = { parts.start.x, parts.controls.bottom() - 16 - button_h, mode_w, button_h };
    parts.farming = { parts.leveling.right() + 12, parts.leveling.y, parts.start.right() - parts.leveling.right() - 12, button_h };
    return parts;
}

void stat_cell(Canvas& canvas, const Rect& cell, std::string_view label, const std::string& value, Colour colour) {
    caption(canvas, cell.x + 14, cell.y + 12, label);
    canvas.text(cell.x + 14, cell.y + 33, fit(canvas, value, Face::body, cell.wide - 28), Face::body, colour);
}

void draw_overview(Canvas& canvas, const Model& model, int mouse_x, int mouse_y) {
    const OverviewParts parts = overview_parts();
    const auto& status = model.status;
    const State state = state_of(model);

    // Banner: the goal in plain words.
    box(canvas, parts.banner, kCardFill, kBronzeDim);
    accent(canvas, parts.banner, state_colour(state));
    caption(canvas, parts.banner.x + 18, parts.banner.y + 17, "CURRENT GOAL");
    std::string goal = status.objective;
    if (state == State::off) goal = "Autopilot is off. Press Start or F10 and the bot plays this character.";
    if (state == State::unavailable) goal = "Autopilot only plays in a local single-player game.";
    if (state == State::paused) goal = "Paused. " + goal;
    canvas.text(parts.banner.x + 18, parts.banner.y + 41, fit(canvas, goal, Face::body, parts.banner.wide - 36), Face::body, kParchment);

    // Now: live status.
    box(canvas, parts.now, kCardFill, kBronzeDim);
    caption(canvas, parts.now.x + 16, parts.now.y + 18, "RIGHT NOW");
    const int col_w = (parts.now.wide - 32) / 2;
    const Rect left{ parts.now.x + 2, parts.now.y + 34, col_w + 14, 54 };
    const Rect right{ parts.now.x + col_w + 16, parts.now.y + 34, col_w + 14, 54 };
    constexpr int pitch = 54;
    const auto cell = [&](const Rect& base, int row) { return Rect{ base.x, base.y + row * pitch, base.wide, 50 }; };
    stat_cell(canvas, cell(left, 0), "DOING", status.enabled ? std::string(phase_word(status.phase)) : std::string("-"), kParchment);
    stat_cell(canvas, cell(right, 0), "MODE", std::string(mode_word(status.mode)), kParchment);
    stat_cell(canvas, cell(left, 1), "AREA", model.area.empty() ? "-" : model.area, kParchment);
    stat_cell(canvas, cell(right, 1), "DIFFICULTY, LEVEL", std::format("{}  {}", d2d::autopilot::difficulty_label(status.difficulty), status.character_level), kParchment);
    stat_cell(canvas, cell(left, 2), "FARM TARGET", std::string(d2d::autopilot::farm_name(status.farm_target)),
              status.mode == Mode::farming ? kGold : kMuted);
    stat_cell(canvas, cell(right, 2), "BUILD", status.build == Build::automatic ? std::format("Auto (from Lvl {})", d2d::autopilot::endgame_level(model.character_class))
                                                                : std::format("{} ({})", build_name(status.build, model.character_class),
                                                                              status.build == Build::leveling ? "leveling" : "endgame"), kParchment);

    // Controls.
    box(canvas, parts.controls, kCardFill, kBronzeDim);
    caption(canvas, parts.controls.x + 16, parts.controls.y + 18, "CONTROLS");
    const bool local = model.local_game;
    if (!status.enabled) {
        button(canvas, parts.start, "Start Autopilot", "F10", ButtonStyle::primary, { parts.start.contains(mouse_x, mouse_y), local });
    } else {
        button(canvas, parts.start, status.paused ? "Resume" : "Pause", "F11", status.paused ? ButtonStyle::primary : ButtonStyle::normal,
               { parts.start.contains(mouse_x, mouse_y), true });
    }
    canvas.text(parts.leveling.x, parts.leveling.y - 18, "MODE", Face::small, kMuted);
    canvas.text(parts.farming.right(), parts.leveling.y - 18, "F9", Face::small, kFaint, Align::right);
    button(canvas, parts.leveling, "Leveling", "", status.mode == Mode::leveling ? ButtonStyle::active : ButtonStyle::normal,
           { parts.leveling.contains(mouse_x, mouse_y), status.enabled });
    button(canvas, parts.farming, "Farming", "", status.mode == Mode::farming ? ButtonStyle::active : ButtonStyle::normal,
           { parts.farming.contains(mouse_x, mouse_y), status.enabled });

    // Telemetry strip.
    box(canvas, parts.stats, kCardFill, kBronzeDim);
    const int cells = 4;
    const int cell_w = parts.stats.wide / cells;
    const std::string values[] = { std::to_string(status.runs), std::to_string(status.deaths), std::to_string(status.chickens),
                                   std::to_string(status.notable_stashed) };
    constexpr std::string_view labels[] = { "RUNS FINISHED", "DEATHS", "EMERGENCY EXITS", "ITEMS STASHED" };
    for (int index = 0; index < cells; ++index) {
        const Rect stat{ parts.stats.x + index * cell_w, parts.stats.y, cell_w, parts.stats.high };
        if (index > 0) canvas.fill({ stat.x, stat.y + 12, 1, stat.high - 24 }, kBronzeDim);
        caption(canvas, stat.x + 16, stat.y + 16, labels[index]);
        canvas.text(stat.x + 16, stat.y + 39, values[index], Face::body, index == 1 && status.deaths > 0 ? kRed : kParchment);
    }
}

Action press_overview(int x, int y, const Model& model, d2d::autopilot::Brain& brain) {
    const OverviewParts parts = overview_parts();
    if (parts.start.contains(x, y)) {
        if (model.status.enabled) return Action::toggle_pause;
        return model.local_game ? Action::toggle_enabled : Action::none;
    }
    if (model.status.enabled && parts.leveling.contains(x, y)) brain.set_mode(Mode::leveling);
    if (model.status.enabled && parts.farming.contains(x, y)) brain.set_mode(Mode::farming);
    return Action::none;
}

// --- Farming tab -------------------------------------------------------------------

struct FarmingParts {
    Rect leveling, farming;
    Rect list;        // the card holding the targets
    int columns = 2;
};

FarmingParts farming_parts() {
    FarmingParts parts;
    const Rect content = content_rect();
    const int mode_w = (content.wide - 16) / 2;
    parts.leveling = { content.x, content.y + 24, mode_w, 46 };
    parts.farming = { parts.leveling.right() + 16, parts.leveling.y, content.right() - parts.leveling.right() - 16, 46 };
    parts.list = { content.x, parts.leveling.bottom() + 40, content.wide, content.bottom() - parts.leveling.bottom() - 40 };
    return parts;
}

void mode_card(Canvas& canvas, const Rect& rect, std::string_view title, std::string_view detail, bool selected, bool hover, bool enabled) {
    box(canvas, rect, selected ? Colour{ 48, 40, 24 } : hover && enabled ? kHover : kCardFill, selected ? kGoldEdge : kBronzeDim);
    if (selected) accent(canvas, rect, kGoldEdge);
    canvas.text(rect.x + 18, rect.mid_y() - 9, title, Face::body, selected ? kGold : enabled ? kParchment : kMuted);
    canvas.text(rect.x + 18, rect.mid_y() + 11, detail, Face::small, kMuted);
    if (selected) canvas.text(rect.right() - 16, rect.mid_y(), "Current", Face::small, kGold, Align::right);
}

void draw_farming(Canvas& canvas, const Model& model, int mouse_x, int mouse_y) {
    const FarmingParts parts = farming_parts();
    const auto& status = model.status;
    caption(canvas, content_rect().x, content_rect().y + 6, "WHAT THE BOT WORKS TOWARD");
    canvas.text(content_rect().right(), content_rect().y + 6, "F9 switches", Face::small, kFaint, Align::right);
    mode_card(canvas, parts.leveling, "Leveling", "Quests and leveling areas, act by act", status.mode == Mode::leveling,
              parts.leveling.contains(mouse_x, mouse_y), status.enabled);
    mode_card(canvas, parts.farming, "Farming", "Repeat runs to the target chosen below", status.mode == Mode::farming,
              parts.farming.contains(mouse_x, mouse_y), status.enabled);
    canvas.text(parts.list.x, parts.list.y - 16, "FARM TARGET", Face::small, kMuted);
    canvas.text(parts.list.right(), parts.list.y - 16, "Choosing a target switches to Farming    -    F12 picks the next", Face::small, kFaint, Align::right);
    box(canvas, parts.list, kStone, kBronzeDim);
    const auto targets = d2d::autopilot::farm_targets();
    const int count = int(targets.size());
    for (int index = 0; index < count; ++index) {
        const Rect rect = farm_rect(index, count);
        const bool selected = status.farm_target == targets[std::size_t(index)];
        const bool hover = rect.contains(mouse_x, mouse_y) && status.enabled;
        box(canvas, rect, selected ? Colour{ 48, 40, 24 } : hover ? kHover : kCardFill, selected ? kGoldEdge : kBronzeDim);
        if (selected) accent(canvas, rect, kGoldEdge);
        const int text_x = rect.x + 16;
        const std::string_view name = d2d::autopilot::farm_name(targets[std::size_t(index)]);
        canvas.text(text_x, rect.mid_y(), name, Face::body, selected ? kGold : status.enabled ? kParchment : kMuted);
        const int name_w = canvas.measure(name, Face::body);
        const std::string_view tag = status.mode == Mode::farming ? "Target" : "Chosen";
        const int space = rect.wide - 30 - name_w - 16;
        // Preserve the original tag spacing for the five-row layout.
        const int tag_width = selected ? canvas.measure(count <= 10 ? "Target" : tag, Face::small) : 0;
        const bool show_tag = selected && tag_width <= space;
        const int offset = show_tag ? tag_width + 14 : 0;
        const auto where = farm_where(targets[std::size_t(index)]);
        const int available = space - offset;
        if (available >= canvas.measure("...", Face::small)) {
            canvas.text(rect.right() - 14 - offset, rect.mid_y(), fit(canvas, where, Face::small, available), Face::small, kMuted, Align::right);
        }
        if (show_tag) canvas.text(rect.right() - 14, rect.mid_y(), tag, Face::small, kGold, Align::right);
    }
}

void press_farming(int x, int y, const Model& model, d2d::autopilot::Brain& brain) {
    if (!model.status.enabled) return;
    const FarmingParts parts = farming_parts();
    if (parts.leveling.contains(x, y)) brain.set_mode(Mode::leveling);
    if (parts.farming.contains(x, y)) brain.set_mode(Mode::farming);
    const auto targets = d2d::autopilot::farm_targets();
    const int count = int(targets.size());
    for (int index = 0; index < count; ++index) {
        if (!farm_rect(index, count).contains(x, y)) continue;
        brain.set_farm_target(targets[std::size_t(index)]);
        brain.set_mode(Mode::farming);
    }
}

// --- Builds tab ---------------------------------------------------------------------

constexpr Build kBuilds[] = { Build::automatic, Build::leveling, Build::endgame };

Rect build_rect(int index) {
    const Rect content = content_rect();
    const int top = content.y + 26;
    const int gap = 16;
    const int card_h = (content.high - 26 - 2 * gap) / 3;
    return { content.x, top + index * (card_h + gap), content.wide, card_h };
}

void draw_builds(Canvas& canvas, const Model& model, int mouse_x, int mouse_y) {
    const Rect content = content_rect();
    caption(canvas, content.x, content.y + 6, "HOW THE BOT SPENDS NEW SKILL POINTS");
    canvas.text(content.right(), content.y + 6, "A change guides future points; spent points stay", Face::small, kFaint, Align::right);
    const int cls = model.character_class;
    for (int index = 0; index < 3; ++index) {
        const Rect rect = build_rect(index);
        const Build build = kBuilds[index];
        const bool selected = model.status.build == build;
        const bool hover = rect.contains(mouse_x, mouse_y);
        box(canvas, rect, selected ? Colour{ 48, 40, 24 } : hover ? kHover : kCardFill, selected ? kGoldEdge : kBronzeDim);
        if (selected) accent(canvas, rect, kGoldEdge);
        // Radio mark.
        const Rect mark{ rect.x + 22, rect.mid_y() - 9, 18, 18 };
        canvas.frame(mark, selected ? kGoldEdge : kBronze);
        if (selected) canvas.fill({ mark.x + 5, mark.y + 5, 8, 8 }, kGold);
        const int text_x = mark.right() + 20;
        std::string title, plan, detail;
        if (build == Build::automatic) {
            title = "Auto";
            plan = std::format("{}  ->  {}", build_name(Build::leveling, cls), build_name(Build::endgame, cls));
            detail = std::format("Starts with the leveling plan and moves to the endgame plan from level {}. May use an Akara reset.",
                                 d2d::autopilot::endgame_level(cls));
        } else {
            title = build == Build::leveling ? "Leveling plan" : "Endgame plan";
            plan = std::string(build_name(build, cls));
            detail = "Keeps this plan at every level. No automatic resets.";
        }
        canvas.text(text_x, rect.y + 24, title, Face::body, selected ? kGold : kParchment);
        const int title_w = canvas.measure(title, Face::body);
        canvas.text(text_x + title_w + 18, rect.y + 24, plan, Face::body, kGold);
        int line_y = rect.y + 50;
        for (const auto& line : wrap(canvas, detail, Face::small, rect.right() - 20 - text_x - (selected ? 80 : 0))) {
            canvas.text(text_x, line_y, line, Face::small, kMuted);
            line_y += 17;
        }
        if (selected) canvas.text(rect.right() - 20, rect.y + 24, "Selected", Face::small, kGold, Align::right);
    }
}

void press_builds(int x, int y, d2d::autopilot::Brain& brain) {
    for (int index = 0; index < 3; ++index)
        if (build_rect(index).contains(x, y)) brain.set_build(kBuilds[index]);
}

// --- Party tab ----------------------------------------------------------------------

struct PartyParts {
    Rect roster;
    Rect open;
    Rect note;
};

PartyParts party_parts() {
    PartyParts parts;
    const Rect content = content_rect();
    parts.roster = { content.x, content.y, content.wide, content.high - 70 };
    parts.open = { content.right() - 142, content.bottom() - 46, 142, 42 };
    parts.note = { content.x, content.bottom() - 46, content.wide - 240, 42 };
    return parts;
}

constexpr std::string_view kMeters[] = { "Totals", "Sources", "Support", "Last Game", "Hall" };

Rect meters_button(int index = 0) {
    const auto note = party_parts().note;
    return { note.x + index * 84, note.y - 12, 80, 34 };
}

constexpr std::string_view kHallPages[] = { "Career", "Bests", "Awards" };

Rect hall_button(int index) {
    const auto roster = party_parts().roster;
    return { roster.right() - 256 + index * 82, roster.y + 4, 78, 28 };
}

void draw_meters(Canvas& canvas, const Model& model, const Rect& roster, int view, int hall_view, int mouse_x, int mouse_y) {
    for (int index = 0; index < int(std::size(kMeters)); ++index) {
        const auto rect = meters_button(index + 1);
        button(canvas, rect, kMeters[index], {}, index == view ? ButtonStyle::active : ButtonStyle::normal,
               { rect.contains(mouse_x, mouse_y), true, true });
    }
    std::int64_t sum = 0;
    for (const auto& row : model.party) sum += row.totals.total();
    const int width = model.small_screen ? 548 : roster.wide - 12;
    const auto line = [&](int y, const std::array<std::string, 6>& cells, Colour ink) {
        constexpr int stops[] = { 0, 23, 40, 55, 70, 85, 100 };
        for (int col = 0; col < 6; ++col) {
            const int start = width * stops[col] / 100, end = width * stops[col + 1] / 100;
            canvas.text(roster.x + 11 + start, y, fit(canvas, cells[std::size_t(col)], Face::small, end - start - 8),
                        Face::small, ink);
        }
    };
    if (view == 4 && model.hall) {
        const auto& hall = *model.hall;
        const auto difficulty = hall.difficulty() == 2 ? "Hell" : hall.difficulty() == 1 ? "Nightmare" : "Normal";
        canvas.text(roster.x + 12, roster.y + 18, std::format("HALL OF FAME   /   {}", difficulty), Face::small, kGold);
        for (int index = 0; index < int(std::size(kHallPages)); ++index) {
            const auto rect = hall_button(index);
            button(canvas, rect, kHallPages[index], {}, index == hall_view ? ButtonStyle::active : ButtonStyle::normal,
                   { rect.contains(mouse_x, mouse_y), true, true });
        }
        const auto number = [](std::int64_t value) { return std::to_string(value); };
        if (hall_view == 2) line(roster.y + 47, { "WINS", "DAMAGE", "KILLS", "BURST", "RAISE", "STREAK" }, kGold);
        else if (hall_view == 1) line(roster.y + 47, { "BESTS", "DAMAGE", "KILLS", "BEST 5s", "STREAK", "GAMES" }, kGold);
        else line(roster.y + 47, { "HERO", "DAMAGE", "KILLS", "GAMES", "BEST 5s", "WINS" }, kGold);
        int top = roster.y + 58;
        for (const auto& hero : model.party) {
            if (top + 21 > roster.bottom() - 36) break;
            const auto row = hall.career(hero.name);
            const auto ink = row.games ? kParchment : kMuted;
            canvas.fill({ roster.x + 6, top, width, 20 }, row.streak && hall_view == 2 ? Colour{ 40, 59, 54 } : kCardFill);
            if (hall_view == 2)
                line(top + 10, { hero.name, number(row.damage_wins), number(row.kill_wins), number(row.burst_wins),
                                 number(row.support_wins), number(row.streak) }, ink);
            else if (hall_view == 1)
                line(top + 10, { hero.name, number(row.best_damage / 256), number(row.best_kills), number(row.burst / 256),
                                 number(row.longest), number(row.games) }, ink);
            else
                line(top + 10, { hero.name, number(row.damage / 256), number(row.kills), number(row.games),
                                 number(row.burst / 256), number(row.damage_wins) }, ink);
            top += 22;
        }
        const auto hint = hall_view == 2 ? "Raise wins use active seconds. Streak counts consecutive damage wins." :
                          hall_view == 1 ? "Single-game records and longest damage win streak." :
                          "Completed games on this difficulty. Wins count outright damage leads.";
        canvas.text(roster.x + 12, roster.bottom() - 24, fit(canvas, hint, Face::small, width - 16), Face::small, kMuted);
        if (!hall.saved())
            canvas.text(roster.x + 12, roster.bottom() - 9, "History unavailable or unsaved. Using memory.", Face::small, kAmber);
        return;
    }
    if (view == 3) {
        const auto* summary = model.previous;
        const auto note = [&](int offset, std::string_view message, Colour ink) {
            canvas.text(roster.x + 12, roster.y + offset, fit(canvas, message, Face::small, width - 16), Face::small, ink);
        };
        if (!summary || !summary->ticks) {
            note(24, "Finish a game with party activity to see its highlights here.", kMuted);
            return;
        }
        const auto clock_text = [](std::int64_t ticks) {
            return std::format("{}:{:02}", ticks / 1500, ticks / 25 % 60);
        };
        const auto marked = [](std::int64_t value, bool best) {
            return std::to_string(value) + (best ? "*" : "");
        };
        const auto difficulty = summary->difficulty == 2 ? "Hell" : summary->difficulty == 1 ? "Nightmare" : "Normal";
        std::int64_t damage = 0, kills = 0;
        for (const auto& row : summary->results) {
            damage += row.damage;
            kills += row.kills;
        }
        note(15, std::format("{}   /   {}   /   {} damage   /   {} kills   /   {} unassigned",
                             difficulty, clock_text(summary->ticks), damage / 256, kills, summary->unassigned / 256), kGold);
        line(roster.y + 40, { "HERO", "DAMAGE", "KILLS", "BEST 5s", "ENDED", "RAISE s" }, kMuted);
        int top = roster.y + 52;
        for (const auto& row : summary->results) {
            if (top + 21 > roster.bottom() - 42) break;
            const bool leading = damage && row.damage == summary->results.front().damage;
            canvas.fill({ roster.x + 6, top, width, 20 }, leading ? Colour{ 40, 59, 54 } : kCardFill);
            line(top + 10, { row.name, marked(row.damage / 256, row.damage_best), marked(row.kills, row.kills_best),
                            marked(row.burst / 256, row.burst_best), row.burst ? clock_text(row.when) : "--",
                            std::format("{:.2f}", row.raising) }, leading ? kGold : kParchment);
            top += 22;
        }
        const auto peak = std::ranges::max_element(summary->results, {}, &PartyResult::burst);
        if (peak != summary->results.end() && peak->burst)
            note(235, std::format("Strongest burst   /   {} dealt {} damage in 5s ending at {}",
                                  peak->name, peak->burst / 256, clock_text(peak->when)), kGreen);
        else note(235, "No damage attributed to a hero.", kMuted);
        note(256, "* Personal best on this difficulty. First games set the baseline.", kMuted);
        return;
    }
    if (view == 1) line(roster.y + 16, { "HERO", "DIRECT", "MERC", "PETS", "DOT", "TOTAL" }, kGold);
    else if (view == 2) line(roster.y + 16, { "HERO", "HIT IN", "DRINKS", "RAISE SEC", "KILLS", "DPS" }, kGold);
    else line(roster.y + 16, { "THIS GAME", "DAMAGE", "SHARE", "5s DPS", "KILLS", "HIT IN" }, kGold);
    int top = roster.y + 30;
    for (const auto& row : model.party) {
        if (top + 26 > roster.bottom()) break;
        const auto& data = row.totals;
        const double share = sum ? double(data.total()) / double(sum) : 0;
        canvas.fill({ roster.x + 6, top, width, 24 }, kCardFill);
        if (!view && share > 0) canvas.fill({ roster.x + 6, top, std::max(1, int(width * share)), 24 }, { 40, 59, 54 });
        const auto ink = row.leader ? kGold : row.joined ? kParchment : kMuted;
        const auto points = [](std::int64_t fine) { return std::to_string(fine / 256); };
        if (view == 1) line(top + 12, { row.name, points(data.direct), points(data.hireling), points(data.pets),
                                        points(data.ongoing), points(data.total()) }, ink);
        else if (view == 2) line(top + 12, { row.name, points(data.incoming), std::to_string(data.potions),
                                 std::format("{:.2f}", data.raising), std::to_string(data.kills), std::format("{:.0f}", data.dps) }, ink);
        else line(top + 12, { row.name, points(data.total()), sum ? std::format("{:.1f}%", share * 100) : "--",
                              std::format("{:.0f}", data.dps), std::to_string(data.kills), points(data.incoming) }, ink);
        top += 26;
    }
    const auto hint = view == 2 ? "Raise seconds count active channels, including interrupted attempts." :
                      std::format("Unassigned damage: {}   /   Excluded from totals and shares", model.unassigned / 256);
    canvas.text(roster.x + 12, roster.bottom() - 14, fit(canvas, hint, Face::small, width - 12), Face::small, kMuted);
}

void draw_party(Canvas& canvas, const Model& model, int mouse_x, int mouse_y, bool meters, int meter_view, int hall_view) {
    const PartyParts parts = party_parts();
    box(canvas, parts.roster, kStone, kBronzeDim);
    const int first_x = parts.roster.x + 18;
    const int cols[] = { first_x, first_x + 170, first_x + 310, first_x + 400 };
    if (!model.party_available) {
        canvas.text(parts.roster.mid_x(), parts.roster.mid_y() - 22, "No offline party in this game", Face::body, kParchment, Align::centre);
        const auto lines = wrap(canvas, "The offline party lets up to seven AI heroes follow your character. It is offered in local "
                                        "softcore expansion games, from the Party button at the top left.", Face::small, parts.roster.wide - 120);
        int y = parts.roster.mid_y() + 8;
        for (const auto& line : lines) { canvas.text(parts.roster.mid_x(), y, line, Face::small, kMuted, Align::centre); y += 17; }
    } else if (meters) {
        draw_meters(canvas, model, parts.roster, meter_view, hall_view, mouse_x, mouse_y);
    } else {
        const int head = parts.roster.y + 22;
        caption(canvas, cols[0], head, "HERO");
        caption(canvas, cols[1], head, "CLASS");
        caption(canvas, cols[2], head, "LEVEL");
        caption(canvas, cols[3], head, "BUILD");
        canvas.text(parts.roster.right() - 18, head, "ROSTER", Face::small, kMuted, Align::right);
        canvas.fill({ parts.roster.x + 12, head + 14, parts.roster.wide - 24, 1 }, kBronzeDim);
        const int rows = std::max(1, int(model.party.size()));
        const int row_h = std::min(36, (parts.roster.bottom() - head - 24) / rows);
        for (int index = 0; index < int(model.party.size()); ++index) {
            const PartyRow& row = model.party[std::size_t(index)];
            const int top = head + 22 + index * row_h;
            const Rect line{ parts.roster.x + 10, top, parts.roster.wide - 20, row_h - 4 };
            box(canvas, line, row.joined || row.leader ? kCardFill : kStone, row.leader ? kBronze : kBronzeDim);
            const int middle = line.mid_y();
            const Colour text = row.joined || row.leader ? kParchment : kMuted;
            canvas.text(cols[0], middle, row.name, Face::body, row.leader ? kGold : text);
            canvas.text(cols[1], middle, row.hero_class, Face::body, text);
            canvas.text(cols[2], middle, row.level, Face::body, text);
            canvas.text(cols[3], middle, row.build, Face::body, row.joined || row.leader ? kGold : kMuted);
            canvas.text(parts.roster.right() - 18, middle, row.leader ? "Leader" : row.joined ? "Joined" : "Bench", Face::small,
                        row.leader ? kGold : row.joined ? kGreen : kMuted, Align::right);
        }
    }
    const std::string note = !model.party_available ? "" : model.party_active
        ? "Join or bench heroes in town. F10 gives the bot control of the leader."
        : "Every hero starts on the bench. Join them in town from the roster.";
    if (model.party_available) {
        const auto rect = meters_button();
        button(canvas, rect, meters ? "Lineup" : "Meters", {}, ButtonStyle::normal, { rect.contains(mouse_x, mouse_y) });
        const auto hint = meters ? "" : note;
        canvas.text(rect.right() + 10, rect.mid_y(), fit(canvas, hint, Face::small, parts.note.wide - 120), Face::small, kMuted);
    }
    button(canvas, parts.open, "Open Roster", "F8", ButtonStyle::normal, { parts.open.contains(mouse_x, mouse_y), model.party_available });
}

Action press_party(int x, int y, const Model& model) {
    if (model.party_available && party_parts().open.contains(x, y)) return Action::open_party;
    return Action::none;
}

// --- Loot tab -----------------------------------------------------------------------

constexpr int kLootLines = 8;
constexpr int kTileGap = 10;

struct LootParts {
    Rect list;
    Rect newer, older;
};

LootParts loot_parts() {
    LootParts parts;
    const Rect content = content_rect();
    const int top = content.y + 52 + 12;
    parts.list = { content.x, top, content.wide, content.bottom() - top - 34 };
    parts.older = { content.right() - 90, content.bottom() - 26, 90, 26 };
    parts.newer = { parts.older.x - 10 - 90, parts.older.y, 90, 26 };
    return parts;
}

Rect loot_tile_rect(int index) {
    const Rect content = content_rect();
    const int tile_w = (content.wide - (kLootKinds - 1) * kTileGap) / kLootKinds;
    return { content.x + index * (tile_w + kTileGap), content.y, tile_w, 52 };
}

int loot_listed(const Model& model, std::optional<LootKind> only) {
    return only ? model.loot_counts[std::size_t(*only)] : int(model.loot.size());
}

// The page there is, for one asked for.
int loot_page(const Model& model, std::optional<LootKind> only, int asked) {
    return std::clamp(asked, 0, std::max(0, (loot_listed(model, only) - 1) / kLootLines));
}

constexpr Rect filter_button() {
    const auto content = content_rect();
    return { content.right() - 294, content.bottom() - 26, 94, 26 };
}

constexpr Rect crafts_button() {
    const auto content = content_rect();
    return { filter_button().x - 100, content.bottom() - 26, 90, 26 };
}

Rect craft_control(int index) {
    const auto area = content_rect();
    return { area.right() - 392 + 100 * index, area.y, 92, 32 };
}

Rect recipe_switch() {
    const auto area = content_rect();
    return { area.x + 104, area.y, 146, 32 };
}

Rect base_button() {
    const auto area = content_rect();
    return { area.right() - 118, area.bottom() - 56, 118, 30 };
}

void draw_crafts(Canvas& canvas, const CraftReport& report, std::size_t selected, std::size_t choice, int mouse_x, int mouse_y) {
    const auto area = content_rect();
    const auto count = report.options.size();
    const auto control = [&](int index, std::string_view label, bool enabled) {
        const auto spot = craft_control(index);
        button(canvas, spot, label, "", ButtonStyle::normal, { spot.contains(mouse_x, mouse_y), enabled });
    };
    canvas.text(area.x, area.y + 16, report.words ? "RUNES" : "CUBE", Face::body, kGold);
    button(canvas, recipe_switch(), report.words ? "Cube recipes" : "Runewords", "", ButtonStyle::normal,
           { recipe_switch().contains(mouse_x, mouse_y), true });
    control(0, "Previous", selected > 0);
    control(1, "Next", selected + 1 < count);
    control(2, "Rescan", true);
    control(3, "Back", true);
    const auto summary = std::format("{} of {} recipes supplied   /   {}", report.ready, count,
                                     report.shared ? "Party and shared storage" : "Party storage only");
    canvas.text(area.x, area.y + 51, summary, Face::small, kMuted);
    if (!report.words && !report.cube) canvas.text(area.right(), area.y + 51, "Leader needs Cube", Face::small, kRed, Align::right);
    if (selected >= count) {
        canvas.text(area.mid_x(), area.mid_y(), "No eligible recipes", Face::body, kMuted, Align::centre);
        return;
    }
    const auto& option = report.options[selected];
    const auto title = std::format("{} / {}   {}", selected + 1, count, option.name);
    canvas.text(area.x, area.y + 79, fit(canvas, title, Face::body, area.wide - 160), Face::body, kGold);
    const auto status = option.verified ? "Supplied" : option.missing ? std::format("Missing {}", option.missing) :
                        report.words ? "Need base" : "Recipe conflict";
    canvas.text(area.right(), area.y + 79, status, Face::body, option.verified ? kGreen : kRed, Align::right);
    const auto line = [&](int row, std::string_view name, std::string_view quantity, std::string_view source, Colour colour) {
        const int middle = area.y + 109 + row * 26;
        if (row % 2) canvas.fill({ area.x, middle - 12, area.wide, 24 }, kCardFill);
        canvas.text(area.x + 6, middle, fit(canvas, name, Face::small, 232), Face::small, colour);
        canvas.text(area.x + 248, middle, fit(canvas, quantity, Face::small, 100), Face::small, colour);
        canvas.text(area.x + 360, middle, fit(canvas, source, Face::small, 284), Face::small, kMuted);
    };
    if (report.words) line(0, "SOCKET ORDER", "STATUS", "SOURCE", kGold);
    else line(0, "INGREDIENT", "HAVE / NEED", "FIRST SOURCE", kGold);
    int row = 0;
    for (const auto& part : option.parts) {
        if (report.words) {
            ++row;
            line(row, std::format("{}.  {}", row, part.name), part.have ? "Held" : "Missing", part.source, part.have ? kGreen : kRed);
            continue;
        }
        const auto quantity = std::format("{} / {}", part.have, part.need);
        line(++row, part.name, quantity, part.have ? part.source : "--", part.have >= part.need ? kGreen : kRed);
    }
    if (report.words) {
        if (choice >= option.bases.size()) {
            canvas.text(area.x, area.bottom() - 42, fit(canvas, "Needs a base:  " + option.types, Face::body, area.wide), Face::body, kRed);
        } else {
            const auto& base = option.bases[choice];
            const auto label = std::format("Base {} / {}   {}", choice + 1, option.bases.size(), base.label);
            canvas.text(area.x, area.bottom() - 41, fit(canvas, label, Face::small, area.wide - 130), Face::small, kGold);
            button(canvas, base_button(), "Next base", "", ButtonStyle::normal,
                   { base_button().contains(mouse_x, mouse_y), option.bases.size() > 1 });
        }
        const auto note = option.bases.empty() ? "Plain or superior, with exactly that many sockets, all empty." :
                          option.bases[choice].heroes.empty() ? std::string("No estimated hero upgrade at current levels") :
                          "Estimated upgrades   /   " + option.bases[choice].heroes;
        canvas.text(area.x, area.bottom() - 12, fit(canvas, note, Face::small, area.wide), Face::small, kMuted);
        return;
    }
    canvas.text(area.x, area.bottom() - 15, "Alternatives share stock. Check valuable items before crafting. No items moved.", Face::small, kMuted);
}

constexpr Rect filter_step(int row, bool increase) {
    const auto content = content_rect();
    return { content.right() - (increase ? 50 : 184), content.y + 72 + row * 39, 38, 31 };
}

constexpr Rect filter_action(int index) {
    const auto content = content_rect();
    return { content.x + index * 132, content.bottom() - 34, 124, 34 };
}

constexpr std::array<std::string_view, 5> kFilterActions{ "Leveling", "Farming", "Endgame", "Cancel", "Save" };
constexpr std::array<float, 3> kMinimums{ 3.f, 4.f, 5.f };

void draw_filter(Canvas& canvas, const autopilot::LootFilter& filter, bool failed, int mouse_x, int mouse_y) {
    const Rect content = content_rect();
    caption(canvas, content.x, content.y + 8, "RARE ITEMS    /    MINIMUM STASH SCORE");
    canvas.text(content.x, content.y + 31, "Sell spare rares below the score. Upgrades and reserved items stay protected.", Face::small, kParchment);
    canvas.text(content.x, content.y + 50, "Off uses ordinary rules. Rings always keep 3+ points or 20%+ magic find.", Face::small, kMuted);
    const auto control = [&](Rect rect, std::string_view label, ButtonStyle style) {
        button(canvas, rect, label, {}, style, { .hover = rect.contains(mouse_x, mouse_y) });
    };
    for (std::size_t index = 0; index < filter.stash.size(); ++index) {
        const auto less = filter_step(int(index), false), more = filter_step(int(index), true);
        const float score = filter.stash[index];
        box(canvas, { content.x, less.y - 2, content.wide, 35 }, kCardFill, kBronzeDim);
        canvas.text(content.x + 14, less.mid_y(), autopilot::kFamilyNames[index], Face::body, kParchment);
        control(less, "-", ButtonStyle::normal);
        control(more, "+", ButtonStyle::normal);
        canvas.text((less.right() + more.x) / 2, less.mid_y(), score < 0 ? "Off" : std::format("{:g} / 6", score), Face::body, kGold, Align::centre);
    }
    if (failed) canvas.text(content.x, content.bottom() - 55, "Could not save autopilot-loot.cfg. Settings unchanged.", Face::small, kRed);
    for (std::size_t index = 0; index < kFilterActions.size(); ++index)
        control(filter_action(int(index)), kFilterActions[index], index == 4 ? ButtonStyle::primary : ButtonStyle::normal);
}

void press_filter(int x, int y, std::optional<autopilot::LootFilter>& draft, bool& failed) {
    for (std::size_t index = 0; index < draft->stash.size(); ++index) {
        float& score = draft->stash[index];
        if (filter_step(int(index), false).contains(x, y)) score = score <= 0 ? -1.f : score - 0.5f;
        if (filter_step(int(index), true).contains(x, y)) score = std::clamp(score + 0.5f, 0.f, 6.f);
    }
    for (std::size_t index = 0; index < kMinimums.size(); ++index)
        if (filter_action(int(index)).contains(x, y)) draft->stash.fill(kMinimums[index]);
    if (filter_action(3).contains(x, y)) draft.reset();
    if (filter_action(4).contains(x, y)) {
        failed = !autopilot::save_thresholds(*draft);
        if (!failed) draft.reset();
    }
}

void draw_loot(Canvas& canvas, const Model& model, std::optional<LootKind> only, int asked, int mouse_x, int mouse_y) {
    constexpr std::string_view labels[] = { "UNIQUES", "SETS", "RARES", "RUNES", "GEMS", "CHARMS" };
    for (int index = 0; index < kLootKinds; ++index) {
        const Rect tile = loot_tile_rect(index);
        const int count = model.loot_counts[std::size_t(index)];
        const bool selected = only && int(*only) == index;
        box(canvas, tile, selected ? Colour{ 48, 40, 24 } : tile.contains(mouse_x, mouse_y) ? kHover : kCardFill, selected ? kGoldEdge : kBronzeDim);
        caption(canvas, tile.x + 12, tile.y + 15, labels[index]);
        canvas.text(tile.x + 12, tile.y + 36, std::to_string(count), Face::body, count == 0 ? kFaint : selected ? kGold : kParchment);
    }

    const LootParts parts = loot_parts();
    const Rect& list = parts.list;
    box(canvas, list, kStone, kBronzeDim);
    const int listed = loot_listed(model, only), page = loot_page(model, only, asked);
    const int cols[] = { list.x + 14, list.x + 262, list.x + 352, list.x + 510 };
    if (listed == 0) {
        canvas.text(list.mid_x(), list.mid_y() - 12, only ? "None of these yet" : "Nothing found yet", Face::body, kParchment, Align::centre);
        canvas.text(list.mid_x(), list.mid_y() + 14, "Good items the heroes pick up are listed here, newest first.", Face::small, kMuted, Align::centre);
    } else {
        const int head = list.y + 14;
        constexpr std::string_view heads[] = { "ITEM", "FOUND BY", "WHERE", "NOW" };
        for (int index = 0; index < 4; ++index) caption(canvas, cols[index], head, heads[index]);
        canvas.fill({ list.x + 10, head + 11, list.wide - 20, 1 }, kBronzeDim);
        const int row_h = (list.bottom() - head - 14) / kLootLines;
        int skipped = page * kLootLines, line = 0;
        for (auto row = model.loot.rbegin(); row != model.loot.rend() && line < kLootLines; ++row) {
            if (only && row->kind != *only) continue;
            if (skipped > 0) { --skipped; continue; }
            const int middle = head + 14 + line * row_h + row_h / 2;
            const auto cell = [&](int column, std::string_view value, Colour colour) {
                const int end = column == 3 ? list.right() - 10 : cols[column + 1] - 10;
                canvas.text(cols[column], middle, fit(canvas, value, Face::small, end - cols[column]), Face::small, colour);
            };
            cell(0, row->name, row->colour);
            cell(1, row->finder, kParchment);
            cell(2, row->area, kMuted);
            cell(3, row->now, row->now.starts_with("Worn") ? kGreen : kMuted);
            ++line;
        }
    }
    const int middle = parts.older.mid_y();
    const std::string range = listed == 0 ? "" : std::format("{} - {} of {}     ", page * kLootLines + 1, std::min(listed, (page + 1) * kLootLines), listed);
    const auto gold = std::format("{}Gold picked up: {}", range, model.loot_gold);
    canvas.text(list.x, middle, fit(canvas, gold, Face::small, crafts_button().x - list.x - 6), Face::small, kMuted);
    const auto turn = [&](const Rect& rect, std::string_view label, bool there) {
        box(canvas, rect, !there ? kStone : rect.contains(mouse_x, mouse_y) ? kHover : kRaised, there ? kBronze : kBronzeDim);
        canvas.text(rect.mid_x(), rect.mid_y(), label, Face::small, there ? kParchment : kFaint, Align::centre);
    };
    turn(crafts_button(), "Crafting", model.local_game && model.scan_crafts);
    turn(filter_button(), "Filters", true);
    turn(parts.newer, "Newer", page > 0);
    turn(parts.older, "Older", (page + 1) * kLootLines < listed);
}

// A tile lists its own kind alone, and once more all of them.
void press_loot(int x, int y, const Model& model, std::optional<LootKind>& only, int& page) {
    for (int index = 0; index < kLootKinds; ++index) {
        if (!loot_tile_rect(index).contains(x, y)) continue;
        const auto kind = LootKind(index);
        only = only == kind ? std::nullopt : std::optional(kind);
        page = 0;
        return;
    }
    const LootParts parts = loot_parts();
    if (parts.newer.contains(x, y)) page = loot_page(model, only, page - 1);
    if (parts.older.contains(x, y)) page = loot_page(model, only, page + 1);
}

// --- Statistics ---------------------------------------------------------------------

constexpr std::string_view kViews[] = { "Session", "Lifetime", "Targets", "Heroes", "Rates", "Career", "Records", "Recap", "Bosses", "Journey" };
constexpr int kRows = 7;

Rect stats_area(const Model& model) {
    auto area = content_rect();
    if (model.small_screen) {
        area.wide = 556;
        area.high = 310;
    }
    return area;
}

Rect view_button(int index, const Model& model) {
    const auto area = stats_area(model);
    const int pitch = (area.wide + 8) / int(std::size(kViews));
    return { area.x + index * pitch, area.y, pitch - 4, 32 };
}

std::string elapsed(std::int64_t millis) {
    const auto seconds = millis / 1000;
    return std::format("{:02}:{:02}:{:02}", seconds / 3600, seconds / 60 % 60, seconds % 60);
}

std::string run_time(std::int64_t millis, std::int64_t runs) {
    return runs ? std::format("{:.2f} s", double(millis) / double(runs) / 1000.0) : "--";
}

void draw_totals(Canvas& canvas, const autopilot::FarmTotals& totals) {
    const auto area = content_rect();
    int index = 0;
    const auto cell = [&](std::string_view label, const std::string& value, Colour colour = kParchment) {
        const Rect rect{ area.x + (index % 3) * 220, area.y + 44 + (index / 3) * 54, 212, 50 };
        box(canvas, rect, kCardFill, kBronzeDim);
        stat_cell(canvas, rect, label, value, colour);
        ++index;
    };
    cell("ACTIVE TIME", elapsed(totals.active_ms), kGold);
    cell("COMPLETED RUNS", std::to_string(totals.runs), kGold);
    cell("FASTEST RUN", run_time(totals.fastest_ms, totals.runs), kGreen);
    cell("AVERAGE RUN", run_time(totals.completed_ms, totals.runs));
    cell("DEATHS", std::to_string(totals.deaths));
    cell("CHICKENS", std::to_string(totals.chickens));
    cell("NET XP / HOUR", std::format("{:.0f}", totals.per_hour(totals.experience)));
    cell("GOLD / HOUR", std::format("{:.0f}", totals.per_hour(totals.gold)));
    cell("GOLD PICKED UP", std::to_string(totals.gold));
    cell("UNIQUES", std::to_string(totals.uniques), kGold);
    cell("SETS", std::to_string(totals.sets), kGreen);
    cell("VEX AND ABOVE", std::to_string(totals.high_runes), kAmber);
    cell("RARE RINGS GRADED", std::to_string(totals.rings));
    cell("3+ / 4+ / 5+ POINTS", std::format("{} / {} / {}", totals.three, totals.four, totals.five));
    cell("6 POINT RINGS", std::to_string(totals.six), kGold);
}

int stats_pages(const autopilot::FarmStats& stats, int view) {
    const auto count = view == 3 ? stats.finders().size() : stats.targets().size();
    return std::max(1, (int(count) + kRows - 1) / kRows);
}

// The checklist follows the shared stash's category order. Filter after counting
// so that searching for one item never changes the category's completion rate.
constexpr int kGrailRows = 7;
constexpr std::string_view kLetters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";

Rect grail_control(int index) {
    const Rect area = content_rect();
    constexpr int edges[] = { 0, 184, 294, 404, 484, 568, 660 };
    return { area.x + edges[index], area.y, edges[index + 1] - edges[index] - 8, 32 };
}

Rect grail_letter(int index) {
    const Rect area = content_rect();
    return { area.x + index * 25, area.bottom() - 26, 23, 26 };
}

struct Checklist {
    int categories = 0, total = 0, found = 0, page = 0, pages = 1;
    std::string_view label = "All categories";
    std::vector<const GrailEntry*> rows;
};

Checklist checklist(const Model& model, const GrailFilter& filter) {
    Checklist list;
    std::string_view previous;
    for (const auto& entry : model.collection) {
        if (entry.category != previous) {
            previous = entry.category;
            ++list.categories;
        }
        if (filter.category && filter.category != list.categories) continue;
        if (filter.category) list.label = entry.category;
        ++list.total;
        list.found += entry.copies > 0;
        if (filter.missing && entry.copies) continue;
        if (filter.ethereal && !entry.ethereal) continue;
        const auto matches = [](char letter, char key) {
            return letter == key || (letter >= 'a' && letter <= 'z' && letter - 'a' == key - 'A');
        };
        if (!filter.query.empty() && !std::ranges::contains_subrange(entry.name, filter.query, matches)) continue;
        list.rows.push_back(&entry);
    }
    list.pages = std::max(1, (int(list.rows.size()) + kGrailRows - 1) / kGrailRows);
    list.page = std::min(filter.page, list.pages - 1);
    return list;
}

void press_grail(int x, int y, const Model& model, GrailFilter& filter) {
    const auto list = checklist(model, filter);
    for (int index = 0; index < 6; ++index) {
        if (!grail_control(index).contains(x, y)) continue;
        filter.page = 0;
        switch (index) {
        case 0: filter.category = (filter.category + 1) % (list.categories + 1); break;
        case 1: filter.missing = !filter.missing; filter.ethereal = false; break;
        case 2: filter.ethereal = !filter.ethereal; filter.missing = false; break;
        case 3: filter = {}; break;
        case 4: filter.page = std::max(0, list.page - 1); break;
        case 5: filter.page = std::min(list.pages - 1, list.page + 1); break;
        }
        return;
    }
    for (int index = 0; index < int(kLetters.size()); ++index) {
        if (grail_letter(index).contains(x, y) && filter.query.size() < 16) {
            filter.query.push_back(kLetters[std::size_t(index)]);
            filter.page = 0;
        }
    }
}

void draw_grail(Canvas& canvas, const Model& model, const GrailFilter& filter, int mouse_x, int mouse_y) {
    const auto list = checklist(model, filter);
    const Rect area = content_rect();
    const auto control = [&](Rect rect, std::string_view label, bool active, bool enabled) {
        const bool hover = enabled && rect.contains(mouse_x, mouse_y);
        box(canvas, rect, hover ? kHover : kRaised, active ? kGoldEdge : kBronzeDim);
        canvas.text(rect.mid_x(), rect.mid_y(), fit(canvas, label, Face::small, rect.wide - 4), Face::small,
                    active ? kGold : enabled ? kParchment : kFaint, Align::centre);
    };
    control(grail_control(0), std::format("{} >", list.label), filter.category != 0, true);
    control(grail_control(1), "Missing", filter.missing, true);
    control(grail_control(2), "Ethereal", filter.ethereal, true);
    control(grail_control(3), "Reset", false, true);
    control(grail_control(4), "Previous", false, list.page > 0);
    control(grail_control(5), "Next", false, list.page + 1 < list.pages);
    const auto progress = std::format("{} / {} found  ({}%)", list.found, list.total, 100 * list.found / std::max(1, list.total));
    canvas.text(area.x, area.y + 49, progress, Face::body, kGold);
    canvas.text(area.right(), area.y + 49, std::format("Page {} / {}", list.page + 1, list.pages), Face::small, kMuted, Align::right);
    const auto line = [&](int index, const std::array<std::string, 5>& cells, Colour colour) {
        constexpr int edges[] = { 0, 212, 294, 384, 482, 652 };
        const int middle = area.y + 75 + index * 28;
        if (index % 2) canvas.fill({ area.x, middle - 13, area.wide, 26 }, kCardFill);
        for (int col = 0; col < 5; ++col)
            canvas.text(area.x + edges[col] + 3, middle, fit(canvas, cells[std::size_t(col)], Face::small, edges[col + 1] - edges[col] - 6),
                        Face::small, col == 0 ? colour : kMuted);
    };
    line(0, { "Item", "Total / Eth", "First UTC", "Finder", "Difficulty / Area" }, kMuted);
    for (int index = 0; index < kGrailRows; ++index) {
        const auto offset = std::size_t(list.page * kGrailRows + index);
        if (offset >= list.rows.size()) break;
        const auto& entry = *list.rows[offset];
        if (!entry.copies) {
            line(index + 1, { entry.name, "Missing", "", "", "" }, kFaint);
            continue;
        }
        const auto& find = filter.ethereal ? entry.first_ethereal : entry.first;
        if (find.hero.empty() && find.area == "Stash") {
            line(index + 1, { entry.name, std::format("{} / {}", entry.copies, entry.ethereal), "--", "--", "Stash import" }, kGold);
            continue;
        }
        constexpr std::string_view levels[] = { "Normal", "NM", "Hell" };
        const auto day = std::chrono::floor<std::chrono::days>(std::chrono::milliseconds(find.millis));
        line(index + 1, { entry.name, std::format("{} / {}", entry.copies, entry.ethereal),
                          std::format("{}", std::chrono::year_month_day(std::chrono::sys_days(day))), find.hero,
                          std::format("{} / {}", levels[find.difficulty], find.area) }, kGold);
    }
    if (list.rows.empty()) canvas.text(area.mid_x(), area.mid_y(), "No matching items", Face::body, kMuted, Align::centre);
    canvas.text(area.x, area.bottom() - 43, std::format("Search: {}", filter.query), Face::small, kGold);
    const auto note = model.grail_warning ? "History incomplete - check file" :
                      model.grail_persistent ? "Identified pickups and stash imports" : "Session only";
    canvas.text(area.right(), area.bottom() - 43, note, Face::small, model.grail_warning ? kRed : kMuted, Align::right);
    for (int index = 0; index < int(kLetters.size()); ++index)
        control(grail_letter(index), kLetters.substr(std::size_t(index), 1), false, filter.query.size() < 16);
}

std::string counted(CareerStats::Count value) {
    auto digits = std::to_string(value);
    for (auto pos = digits.size(); pos > 3; pos -= 3) digits.insert(pos - 3, 1, ',');
    return digits;
}

void draw_career(Canvas& canvas, const CareerStats* stats, bool records) {
    const auto area = content_rect();
    if (!stats) {
        canvas.text(area.mid_x(), area.mid_y(), "Career tracking requires an offline journal.", Face::body, kMuted, Align::centre);
        return;
    }
    const auto& data = *stats;
    const auto heading = std::format("{}   /   {}", data.hero.name, records ? "Personal records" : "Career");
    canvas.text(area.x, area.y + 56, fit(canvas, heading, Face::body, area.wide - 196), Face::body, kGold);
    canvas.text(area.right(), area.y + 56, data.hero.hardcore ? "HARDCORE" : "SOFTCORE", Face::small, kMuted, Align::right);
    if (!data.highest_level) {
        canvas.text(area.mid_x(), area.mid_y(), data.warning ? "Could not load career history." : "Waiting for the first journal event.",
                    Face::body, data.warning ? kRed : kMuted, Align::centre);
        return;
    }
    const auto cell = [&](int column, int row, std::string_view label, CareerStats::Count value, Colour colour) {
        const Rect rect{ area.x + column * 220, area.y + 80 + row * 58, 212, 54 };
        box(canvas, rect, kCardFill, kBronzeDim);
        const auto digits = counted(value);
        const auto face = canvas.measure(digits, Face::body) > rect.wide - 24 ? Face::small : Face::body;
        caption(canvas, rect.x + 12, rect.y + 14, label);
        canvas.text(rect.x + 12, rect.y + 35, fit(canvas, digits, face, rect.wide - 24), face, colour);
    };
    if (records) {
        cell(0, 0, "CURRENT KILL STREAK", data.current.kills, kParchment);
        cell(0, 1, "ELITES THIS LIFE", data.current.elites, kParchment);
        cell(0, 2, "BOSSES THIS LIFE", data.current.bosses, kParchment);
        cell(0, 3, "GOLD THIS LIFE", data.current.gold, kParchment);
        cell(1, 0, "BEST KILL STREAK", data.best.kills, kGreen);
        cell(1, 1, "MOST ELITES IN A LIFE", data.best.elites, kGreen);
        cell(1, 2, "MOST BOSSES IN A LIFE", data.best.bosses, kGreen);
        cell(1, 3, "MOST GOLD IN A LIFE", data.best.gold, kGreen);
        cell(2, 0, "LARGEST GOLD PICKUP", data.largest_drop, kGold);
        cell(2, 1, "LARGEST SALE CREDIT", data.largest_sale, kGold);
        cell(2, 2, "WORST GOLD LOSS", data.worst_gold_loss, kRed);
        cell(2, 3, "WORST XP LOSS", data.worst_experience_loss, kRed);
    } else {
        cell(0, 0, "TOTAL KILLS", data.total.kills, kGold);
        cell(0, 1, "BOSSES", data.total.bosses, kParchment);
        cell(0, 2, "PACK MINIONS", data.minions, kParchment);
        cell(0, 3, "DEATHS", data.deaths, kRed);
        cell(1, 0, "TOTAL ELITES", data.total.elites, kGold);
        cell(1, 1, "CHAMPIONS", data.champions, kParchment);
        cell(1, 2, "UNIQUES", data.uniques, kParchment);
        cell(1, 3, "SUPER UNIQUES", data.supers, kParchment);
        cell(2, 0, "GOLD COLLECTED", data.total.gold, kGold);
        cell(2, 1, "FROM DROPS", data.drops, kParchment);
        cell(2, 2, "FROM SALES", data.sales, kParchment);
        cell(2, 3, "GOLD LOST ON DEATH", data.gold_lost, kRed);
    }
    const std::string note = records ? "A life spans games until death. Each record tracks its own best life."
                                     : std::format("Since tracking began. Bosses may also count as elites. XP lost on death  {}", counted(data.experience_lost));
    canvas.text(area.x, area.bottom() - 12, data.warning ? "Journal incomplete. Totals may be partial." : fit(canvas, note, Face::small, area.wide),
                Face::small, data.warning ? kRed : kMuted);
}

constexpr int kBossView = 8;

Rect difficulty_button(const Model& model, int index) {
    const auto area = stats_area(model);
    return { area.right() - 294 + 100 * index, area.y + 41, 94, 26 };
}

std::string duration_text(std::int64_t millis) {
    return millis ? std::format("{:.2f}s", double(millis) / 1000) : "--";
}

void draw_bosses(Canvas& canvas, const Model& model, int difficulty, int mouse_x, int mouse_y) {
    const auto area = stats_area(model);
    if (!model.journey) {
        canvas.text(area.x, area.y + 56, "Boss records require offline play.", Face::small, kMuted);
        return;
    }
    const auto& journal = *model.journey;
    const auto heading = journal.hero().name + "   /   Act bosses";
    canvas.text(area.x, area.y + 54, fit(canvas, heading, Face::body, area.wide - 300), Face::body, kGold);
    for (int index = 0; index < 3; ++index) {
        const auto rect = difficulty_button(model, index);
        button(canvas, rect, autopilot::difficulty_label(index), {}, index == difficulty ? ButtonStyle::active : ButtonStyle::normal,
               { rect.contains(mouse_x, mouse_y), true, true });
    }
    const auto line = [&](int row, const std::array<std::string, 8>& cells) {
        constexpr int columns[] = { 0, 16, 24, 33, 43, 58, 72, 85, 100 };
        const int y = area.y + 88 + row * 31;
        if (row % 2) canvas.fill({ area.x, y - 14, area.wide, 28 }, kCardFill);
        for (int col = 0; col < 8; ++col) {
            const int start = area.wide * columns[col] / 100, end = area.wide * columns[col + 1] / 100;
            const auto colour = !row ? kMuted : !col ? kGold : col == 4 ? kGreen : kParchment;
            canvas.text(area.x + start + 3, y, fit(canvas, cells[std::size_t(col)], Face::small, end - start - 5), Face::small, colour);
        }
    };
    line(0, { "BOSS", "WIN", "DIED", "LEFT", "FASTEST", "DPS", "HIT IN", "DRINKS" });
    int interrupted = 0;
    const auto& rows = journal.records()[std::size_t(difficulty)];
    for (std::size_t index = 0; index < rows.size(); ++index) {
        const auto& row = rows[index];
        interrupted += row.interrupted;
        line(int(index) + 1, { std::string(kActBosses[index].name), std::to_string(row.wins), std::to_string(row.deaths),
               std::to_string(row.retreats), duration_text(row.fastest), row.fastest ? std::format("{:.0f}", row.best_pace) : "--",
               row.fastest ? std::to_string(row.least_incoming / 256) : "--", row.fastest ? std::to_string(row.least_potions) : "--" });
    }
    const auto status = journal.warning() ? "Journal error. Records may be incomplete." :
                        journal.temporary() ? "Memory only" : std::format("{} interrupted", interrupted);
    canvas.text(area.x, area.bottom() - 38, "Full kills only for best time, highest average DPS, least incoming damage and fewest drinks.",
                Face::small, kMuted);
    canvas.text(area.x, area.bottom() - 14, status, Face::small, journal.warning() ? kRed : kGold);
}

void draw_battle(Canvas& canvas, const Model& model, const Battle& run) {
    const auto& journal = *model.journey;
    const auto index = std::size_t(run.boss);
    const auto& best = journal.records()[std::size_t(run.difficulty)][index];
    const bool active = run.result == Result::active, won = run.result == Result::victory;
    const auto colour = active ? kAmber : won ? kGreen : kRed;
    const Rect card{ kStatus.x, lowered(kStatus, model).bottom() + 3, model.small_screen ? 220 : kStatus.wide, 95 };
    box(canvas, card, kInk, kBronzeDim, 230);
    accent(canvas, card, colour);
    const auto line = [&](int offset, const std::string& text, Colour ink) {
        canvas.text(card.x + 10, card.y + offset, fit(canvas, text, Face::small, card.wide - 18), Face::small, ink);
    };
    const double fraction = std::clamp(double(run.life) / std::max(1, run.maximum), 0.0, 1.0);
    const auto state = active ? std::format("{:.1f}%", fraction * 100) : won ? (run.record ? "Victory  PB" : "Victory") :
                       run.result == Result::death ? "Death" : run.result == Result::retreat ? "Retreat" : "Interrupted";
    line(13, std::format("{}   {}   {}", kActBosses[index].name, state, duration_text(run.millis)), colour);
    const Rect bar{ card.x + 10, card.y + 25, card.wide - 20, 4 };
    canvas.fill(bar, kRaised);
    if (fraction > 0) canvas.fill({ bar.x, bar.y, std::max(1, int(bar.wide * fraction)), bar.high }, colour);
    line(42, std::format("Boss loss {}   {} DPS {:.0f}", run.loss / 256, active ? "3s" : "Avg", active ? journal.recent_pace() : run.pace()), kParchment);
    line(61, std::format("Hit in {}   Potions {}", run.incoming / 256, run.potions), kParchment);
    line(80, std::format("Best {}   {}", duration_text(best.fastest), run.full ? autopilot::difficulty_label(run.difficulty) : "Partial fight"), kGold);
}

constexpr int kRecapView = 7;

Rect recap_button(int index, const Model& model) {
    const auto area = stats_area(model);
    const int pitch = (area.wide + 8) / 5;
    return { area.x + index * pitch, area.bottom() - 30, pitch - 8, 30 };
}

Rect director_button(const Model& model) {
    const auto area = stats_area(model);
    return { area.right() - 128, area.bottom() - 60, 128, 26 };
}

int recap_last(const Recap& recap) {
    return std::max(0, (int(recap.visible()) - 1) / kRows);
}

struct Description {
    std::string title;
    Colour colour;
};

Description describe(const Model& model, const Moment& event) {
    if (event.kind == Highlight::find && event.row < model.loot.size()) {
        const auto& item = model.loot[event.row];
        return { item.finder + " found " + item.name, item.colour };
    }
    if (event.kind == Highlight::run) return { std::format("Cleared {}", autopilot::farm_name(event.detail)), kBlue };
    return { event.detail, event.kind == Highlight::level ? kGreen : event.kind == Highlight::exit ? kAmber : kRed };
}

constexpr int kHighlights = 10;

Rect highlights_button(const Model& model) {
    const auto area = stats_area(model);
    return { area.right() - 126, area.y + 48, 116, 34 };
}

struct Award {
    std::string_view label;
    std::string value;
    Colour colour;
};

std::array<Award, 4> awards(const Expedition& run, const Model& model) {
    std::string find = "--";
    if (run.rank && run.row < model.loot.size()) {
        const auto& item = model.loot[run.row];
        find = std::format("{} / {}", item.finder, item.name.substr(0, item.name.find_first_of("\r\n")));
    }
    return {{
        { "MVP", run.damage ? std::format("{} / {} damage", run.tied ? "Tie" : run.mvp, run.damage / 256) : "--", kGold },
        { "Biggest hit", run.hit ? std::format("{} / {}", run.hitter, run.hit / 256) : "--", kBlue },
        { "Closest escape", run.survivor.empty() ? "--" : std::format("{} / {}% life", run.survivor,
            run.lowest ? std::to_string(run.lowest) : std::string("<1")), kGreen },
        { "Best find", std::move(find), kParchment }
    }};
}

void draw_highlights(Canvas& canvas, const Model& model, int asked, int mouse_x, int mouse_y) {
    const auto area = stats_area(model);
    const auto control = [&](int index, std::string_view label, bool enabled) {
        const auto rect = recap_button(index, model);
        button(canvas, rect, label, {}, ButtonStyle::normal, { rect.contains(mouse_x, mouse_y), enabled, true });
    };
    control(0, "Back", true);
    if (!model.expeditions || model.expeditions->history().empty()) {
        canvas.text(area.x, area.y + 68, "Complete a farming run to see its highlights.", Face::small, kMuted);
        return;
    }
    const auto& history = model.expeditions->history();
    const int last = int(history.size()) - 1, page = std::clamp(asked, 0, last);
    const auto& run = history[std::size_t(page)];
    const auto title = std::format("Run {}   /   {}   /   {}   /   {}", run.number, autopilot::farm_name(run.target),
                                   autopilot::difficulty_label(run.difficulty), elapsed(run.duration));
    canvas.text(area.x + 6, area.y + 57, fit(canvas, title, Face::body, area.wide - 12), Face::body, kGold);
    int top = area.y + 78;
    const int pitch = (area.high - 144) / 4;
    for (const auto& award : awards(run, model)) {
        const Rect card{ area.x, top, area.wide, pitch - 4 };
        box(canvas, card, kCardFill, kBronzeDim);
        accent(canvas, card, award.colour);
        canvas.text(card.x + 14, card.mid_y(), award.label, Face::small, award.colour);
        canvas.text(card.x + 148, card.mid_y(), fit(canvas, award.value, Face::body, area.wide - 160), Face::body, kParchment);
        top += pitch;
    }
    canvas.text(area.x + 6, area.bottom() - 51, "MVP by damage with pets and mercenary. Biggest hit is direct damage only.", Face::small, kMuted);
    control(1, "Latest", page > 0);
    control(3, "Newer", page > 0);
    control(4, "Older", page < last);
}

// A passive extension of the status box. Leave the centre and the pinned inspector clear.
void draw_live(Canvas& canvas, const Model& model, bool live) {
    if (!model.status.enabled || !model.recap || !model.statistics) return;
    if (live && model.journey && model.journey->display()) {
        draw_battle(canvas, model, *model.journey->display());
        return;
    }
    const auto& totals = model.statistics->session();
    const Rect header{ kStatus.x, lowered(kStatus, model).bottom() + 3, model.small_screen ? 220 : kStatus.wide, 42 };
    const auto label = [&](int y, const std::string& text, Colour colour) {
        canvas.text(header.x + 10, y, fit(canvas, text, Face::small, header.wide - 18), Face::small, colour);
    };
    int top = header.y;
    if (live) {
        box(canvas, header, kInk, kBronzeDim, 215);
        accent(canvas, header, kGold);
        label(header.y + 12, std::format("{}   Lv {}   {}", autopilot::difficulty_label(model.status.difficulty),
                                         model.status.character_level, elapsed(totals.active_ms)), kGold);
        label(header.y + 30, std::format("Runs {}   Exits {}   XP {:+}", totals.runs, totals.chickens, totals.experience), kParchment);
        top = header.bottom() + 3;
    }
    const auto& voice = model.recap->commentary;
    if (const auto text = voice.caption(totals.active_ms); !text.empty()) {
        const auto colour = voice.urgent() ? kAmber : kBlue;
        const Rect strip{ header.x, top, header.wide, 24 };
        box(canvas, strip, kInk, kBronzeDim, 225);
        accent(canvas, strip, colour);
        canvas.text(strip.x + 10, strip.mid_y(), fit(canvas, text, Face::small, strip.wide - 18), Face::small, colour);
        top = strip.bottom() + 3;
    }
    if (!live) return;
    if (model.expeditions && !model.expeditions->history().empty()) {
        const auto& run = model.expeditions->history().front();
        if (totals.active_ms >= run.end && totals.active_ms - run.end < 8000 && !model.status.paused) {
            const Rect card{ header.x, top, header.wide, 110 };
            box(canvas, card, kInk, kBronzeDim, 225);
            label(top + 12, std::format("Run {} / {}", run.number, autopilot::farm_name(run.target)), kGold);
            int middle = top + 34;
            for (const auto& award : awards(run, model)) {
                label(middle, std::format("{}: {}", award.label, award.value), award.colour);
                middle += 21;
            }
            return;
        }
    }
    int count = 0;
    for (const auto& event : model.recap->events()) {
        if (count == 3 || totals.active_ms - event.millis >= 8000) break;
        const auto [title, colour] = describe(model, event);
        const Rect row{ header.x, top + count * 23, header.wide, 21 };
        canvas.fill(row, kInk, 205);
        accent(canvas, row, colour);
        label(row.mid_y(), title, colour);
        ++count;
    }
}

void draw_recap(Canvas& canvas, const Model& model, int asked, int mouse_x, int mouse_y, bool live) {
    const auto area = stats_area(model);
    if (!model.recap || !model.statistics) {
        canvas.text(area.x, area.y + 60, "Recap requires offline play.", Face::small, kMuted);
        return;
    }
    const auto& log = *model.recap;
    const auto highlights = highlights_button(model);
    const auto& start = log.baseline();
    const auto& now = model.statistics->session();
    const int last = recap_last(log), page = std::clamp(asked, 0, last);
    const auto line = [&](int y, const std::string& text, Colour colour) {
        canvas.text(area.x + 10, area.y + y, fit(canvas, text, Face::small, highlights.x - area.x - 18), Face::small, colour);
    };
    const Rect banner{ area.x, area.y + 40, area.wide, 50 };
    box(canvas, banner, kCardFill, kBronzeDim);
    accent(canvas, banner, kGold);
    button(canvas, highlights, "Highlights", {}, ButtonStyle::normal, { highlights.contains(mouse_x, mouse_y), true, true });
    line(55, std::format("{}   {}     Runs {}     Deaths {}     Exits {}",
                         log.marked() ? "SINCE MARK" : "SESSION", elapsed(now.active_ms - start.active_ms),
                         now.runs - start.runs, now.deaths - start.deaths, now.chickens - start.chickens), kGold);
    line(76, std::format("Net XP {:+}     Gold {}     Unique {}     Set {}     Vex+ {}", now.experience - start.experience,
                         now.gold - start.gold, now.uniques - start.uniques, now.sets - start.sets, now.high_runes - start.high_runes), kParchment);
    if (!log.visible()) line(120, "Waiting for a level, completed run, notable find, death or emergency exit.", kMuted);
    for (int index = 0; index < kRows; ++index) {
        const auto offset = std::size_t(page * kRows + index);
        if (offset >= log.visible()) break;
        const auto& event = log.events()[offset];
        const auto [title, colour] = describe(model, event);
        const int y = area.y + 105 + index * (model.small_screen ? 22 : 25);
        if (index % 2 == 0) canvas.fill({ area.x, y - 10, area.wide, 21 }, kCardFill);
        const auto place = std::format("{} / {}", autopilot::difficulty_label(event.difficulty), event.area);
        canvas.text(area.x + 8, y, fit(canvas, elapsed(event.millis - start.active_ms), Face::small, 76), Face::small, kMuted);
        const int split = model.small_screen ? 340 : 408;
        canvas.text(area.x + 90, y, fit(canvas, title, Face::small, split - 98), Face::small, colour);
        canvas.text(area.x + split, y, fit(canvas, place, Face::small, area.wide - split - 8), Face::small, kParchment);
    }
    const auto camera = director_button(model);
    const auto info = std::format("Page {} / {}    {}    {}", page + 1, last + 1, log.truncated() ? "Latest 128 only" : "Newest first",
                                  log.marked() ? "Clear mark returns to the whole session." : "Mark now to track what happens while away.");
    canvas.text(area.x + 10, camera.mid_y(), fit(canvas, info, Face::small, camera.x - area.x - 18), Face::small, kMuted);
    button(canvas, camera, model.directed ? "Director on" : "Director off", {}, ButtonStyle::normal,
           { camera.contains(mouse_x, mouse_y), true, true });
    const auto control = [&](int index, std::string_view text, bool enabled) {
        const auto rect = recap_button(index, model);
        button(canvas, rect, text, {}, ButtonStyle::normal, { rect.contains(mouse_x, mouse_y), enabled, true });
    };
    control(0, log.marked() ? "Clear mark" : "Mark now", true);
    control(1, live ? "Live on" : "Live off", true);
    control(2, log.commentary.enabled() ? "Commentary on" : "Commentary off", true);
    control(3, "Newer", page > 0);
    control(4, "Older", page < last);
}

constexpr int kJourneyView = 9;
constexpr std::string_view kChapters[] = { "All", "Progress", "Fights", "Finds", "Setbacks", "Moments" };

Rect chapter_button(const Model& model, int index) {
    const auto area = stats_area(model);
    const int pitch = (area.wide + 6) / int(std::size(kChapters));
    return { area.x + index * pitch, area.y + 41, pitch - 6, 26 };
}

int last_chapter_page(const Journey& journal, Chapter chapter) {
    return std::max(0, (int(journal.count(chapter)) - 1) / kRows);
}

void draw_journey(Canvas& canvas, const Model& model, Chapter chapter, int asked, int mouse_x, int mouse_y) {
    const auto area = stats_area(model);
    if (!model.journey) {
        canvas.text(area.x, area.y + 56, "Journey requires offline play.", Face::small, kMuted);
        return;
    }
    const auto& journal = *model.journey;
    const auto total = journal.count(chapter);
    const int last = last_chapter_page(journal, chapter), page = std::clamp(asked, 0, last);
    const auto control = [&](const Rect& rect, std::string_view name, bool selected, bool enabled) {
        button(canvas, rect, name, {}, selected ? ButtonStyle::active : ButtonStyle::normal,
               { rect.contains(mouse_x, mouse_y), enabled, true });
    };
    for (int index = 0; index < int(std::size(kChapters)); ++index)
        control(chapter_button(model, index), kChapters[index], Chapter(index) == chapter, true);
    const auto state = journal.warning() ? "Journal incomplete" : journal.temporary() ? "Memory only" : "UTC";
    const auto title = std::format("{}   /   {} events   /   {}", journal.hero().name, total, state);
    canvas.text(area.x, area.y + 84, fit(canvas, title, Face::small, area.wide - 10), Face::small, journal.warning() ? kRed : kGold);
    if (!total) canvas.text(area.mid_x(), area.mid_y(), "No events in this chapter yet.", Face::small, kMuted, Align::centre);
    for (int row = 0; row < kRows; ++row) {
        const auto offset = std::size_t(page * kRows + row);
        if (offset >= total) break;
        const auto& event = journal.entry(chapter, offset);
        const int pitch = model.small_screen ? 25 : 29;
        const int y = area.y + 109 + row * pitch;
        if (row % 2 == 0) canvas.fill({ area.x, y - pitch / 2, area.wide, pitch - 1 }, kCardFill);
        const auto time = std::chrono::sys_seconds{ std::chrono::seconds(event.stamp) };
        const auto stamp = std::format("{:%F %R}", time);
        const auto location = std::format("{}  L{}  {}", autopilot::difficulty_label(event.difficulty), event.level, event.area);
        const int split = model.small_screen ? 292 : 326;
        const auto& run = event.battle;
        const bool boss = run.boss >= 0;
        const auto colour = boss ? (run.result == Result::victory ? kGreen : kAmber) :
                            event.chapter == Chapter::finds ? kGold : event.chapter == Chapter::setbacks ? kRed :
                            event.chapter == Chapter::moments ? kGreen : kParchment;
        const auto detail = boss ? std::format("{}   {} in   {} pots", event.title, run.incoming / 256, run.potions) : event.title;
        canvas.text(area.x + 5, y, fit(canvas, stamp, Face::small, 105), Face::small, kMuted);
        canvas.text(area.x + 116, y, fit(canvas, location, Face::small, split - 122), Face::small, kBlue);
        canvas.text(area.x + split, y, fit(canvas, detail, Face::small, area.wide - split - 6), Face::small, colour);
    }
    const auto newer = recap_button(3, model);
    control(recap_button(0, model), "Latest", false, page > 0);
    control(newer, "Newer", false, page > 0);
    control(recap_button(4, model), "Older", false, page < last);
    canvas.text(recap_button(1, model).x + 8, newer.mid_y(), std::format("Page {} / {}", page + 1, last + 1), Face::small, kMuted);
}

void draw_statistics(Canvas& canvas, const Model& model, int view, int asked, int mouse_x, int mouse_y, bool live, Chapter chapter) {
    const auto area = content_rect();
    const auto control = [&](Rect rect, std::string_view label, bool selected, bool enabled) {
        button(canvas, rect, label, {}, selected ? ButtonStyle::active : ButtonStyle::normal,
               { rect.contains(mouse_x, mouse_y), enabled, true });
    };
    for (int index = 0; index < int(std::size(kViews)); ++index)
        control(view_button(index, model), kViews[index], index == view || (index == kRecapView && view == kHighlights), true);
    if (view == kHighlights) {
        draw_highlights(canvas, model, asked, mouse_x, mouse_y);
        return;
    }
    if (view == kJourneyView) {
        draw_journey(canvas, model, chapter, asked, mouse_x, mouse_y);
        return;
    }
    if (view == kBossView) {
        draw_bosses(canvas, model, std::clamp(asked, 0, 2), mouse_x, mouse_y);
        return;
    }
    if (view == kRecapView) {
        draw_recap(canvas, model, asked, mouse_x, mouse_y, live);
        return;
    }
    if (view >= 5) {
        draw_career(canvas, model.career, view == 6);
        return;
    }
    if (!model.statistics) return;
    const auto& stats = *model.statistics;
    if (view < 2) {
        draw_totals(canvas, view == 0 ? stats.session() : stats.lifetime());
        canvas.text(area.x, area.bottom() - 12, stats.save_failed() ? "History save failed. Retrying." :
                    "Active Autopilot time. XP and deaths follow the leader. Loot includes the party.",
                    Face::small, stats.save_failed() ? kRed : kMuted);
        return;
    }
    const bool targets = view != 3;
    const bool rates = view == 4;
    const int pages = stats_pages(stats, view), page = std::clamp(asked, 0, pages - 1);
    const auto line = [&](int row, const std::array<std::string, 6>& cells) {
        constexpr int standard[] = { 0, 190, 290, 378, 475, 565, 652 };
        constexpr int hourly[] = { 0, 190, 272, 354, 436, 518, 652 };
        const auto* offsets = rates ? hourly : standard;
        const int middle = area.y + 58 + row * 32;
        if (row % 2) canvas.fill({ area.x, middle - 15, area.wide, 30 }, kCardFill);
        for (int col = 0; col < 6; ++col)
            canvas.text(area.x + offsets[col] + 4, middle, fit(canvas, cells[std::size_t(col)], Face::small, offsets[col + 1] - offsets[col] - 8),
                        Face::small, row == 0 ? kMuted : col == 0 ? kGold : kParchment);
    };
    int index = -page * kRows;
    if (targets) {
        if (rates) line(0, { "TARGET", "RUNS", "UNIQUE", "SET", "VEX+", "DIE / EXIT" });
        else line(0, { "TARGET", "TIME", "RUNS", "AVG", "XP/H", "GOLD/H" });
        for (const auto& [key, totals] : stats.targets()) {
            if (++index <= 0) continue;
            if (index > kRows) break;
            const auto name = std::string_view(key).substr(2);
            const auto label = name == "leveling" ? std::string_view("Leveling") : autopilot::farm_name(name);
            const auto title = std::format("{} / {}", autopilot::difficulty_label(key.front() - '0'), label);
            if (rates) {
                const auto rate = [&](std::int64_t count) {
                    return totals.active_ms ? std::format("{:.2f}", totals.per_hour(count)) : std::string("--");
                };
                line(index, { title, rate(totals.runs), rate(totals.uniques), rate(totals.sets), rate(totals.high_runes),
                              rate(totals.deaths) + " / " + rate(totals.chickens) });
                continue;
            }
            line(index, { title, elapsed(totals.active_ms),
                          std::to_string(totals.runs), run_time(totals.completed_ms, totals.runs),
                          std::format("{:.0f}", totals.per_hour(totals.experience)), std::format("{:.0f}", totals.per_hour(totals.gold)) });
        }
    } else {
        line(0, { "FINDER", "FINDS", "UNIQUE", "SET", "VEX+", "3+ / RINGS" });
        for (const auto& [name, totals] : stats.finders()) {
            if (++index <= 0) continue;
            if (index > kRows) break;
            line(index, { name, std::to_string(totals.finds), std::to_string(totals.uniques), std::to_string(totals.sets),
                          std::to_string(totals.high_runes), std::format("{} / {}", totals.kept_grade, totals.rings) });
        }
    }
    if (index == 0) canvas.text(area.mid_x(), area.mid_y(), targets ? "No active time yet" : "No finds yet", Face::body, kMuted, Align::centre);
    const auto parts = loot_parts();
    const auto caption_text = rates ? "Per active hour   /   Deaths and emergency exits" :
                              targets ? "Lifetime by selected target" : "Session by original finder";
    canvas.text(area.x, parts.older.mid_y(), std::format("{}   {} / {}", caption_text, page + 1, pages), Face::small, kMuted);
    control(parts.newer, "Prev", false, page > 0);
    control(parts.older, "Next", false, page + 1 < pages);
}

// Gear scans are explicit snapshots. Drawing never inspects or moves items.
Rect gear_button(int index) {
    const auto area = content_rect();
    return { area.right() - 324 + 110 * index, area.y, 104, 32 };
}

Rect party_switch() {
    const auto area = content_rect();
    return { area.x + 171, area.y, 142, 32 };
}

Rect priority_button() {
    const auto area = content_rect();
    return { area.x, area.y + 42, 215, 30 };
}

Rect optimize_button() {
    const auto area = content_rect();
    return { area.right() - 126, area.y + 42, 126, 30 };
}

constexpr std::size_t kPlanRows = 5;
Rect move_row(std::size_t row) {
    const auto area = content_rect();
    return { area.x, area.y + 100 + int(row) * 27, area.wide, 26 };
}

void draw_plan(Canvas& canvas, const autopilot::PartyPlan& plan, std::size_t selected, std::string_view comparison,
               int mouse_x, int mouse_y) {
    const auto area = content_rect();
    const auto count = plan.moves.size();
    const auto control = [&](Rect spot, std::string_view title, bool enabled = true) {
        button(canvas, spot, title, "", ButtonStyle::normal, { spot.contains(mouse_x, mouse_y), enabled });
    };
    canvas.text(area.x, area.y + 16, "PARTY GEAR", Face::body, kGold);
    control(party_switch(), "Individual");
    control(gear_button(0), "Previous", selected > 0);
    control(gear_button(1), "Next", selected + 1 < count);
    control(gear_button(2), "Rescan");
    const auto focus = plan.priority.empty() ? "Priority: Equal" : "1.5x: " + plan.priority;
    control(priority_button(), fit(canvas, focus, Face::body, 195), !plan.heroes.empty());
    canvas.text(area.x + 232, area.y + 57, plan.shared ? "Shared stash included" : "Personal storage only", Face::small, kMuted);
    canvas.text(optimize_button().x - 12, area.y + 57, std::format("{} step{}", count, count == 1 ? "" : "s"), Face::small, kGold, Align::right);
    control(optimize_button(), "Optimize", plan.heroes.size() > 1);
    if (!count) {
        canvas.text(area.mid_x(), area.y + 146, "No eligible party upgrades", Face::body, kParchment, Align::centre);
    } else {
        const auto start = selected / kPlanRows * kPlanRows;
        constexpr int x[] = { 9, 64, 201, 416, 548 };
        constexpr const char* headings[] = { "STEP", "TO", "ITEM", "SLOT", "GAIN" };
        for (int i = 0; i < 5; ++i) caption(canvas, area.x + x[i], area.y + 87, headings[i]);
        for (std::size_t i = start; i < std::min(count, start + kPlanRows); ++i) {
            const auto& tip = plan.moves[i].tip;
            const auto spot = move_row(i - start);
            const bool active = i == selected;
            canvas.fill(spot, active || spot.contains(mouse_x, mouse_y) ? kRaised : kStone);
            if (active) accent(canvas, spot, kGold);
            const auto cell = [&](int col, std::string_view text, Colour colour) {
                const int width = (col == 4 ? area.wide : x[col + 1]) - x[col] - 9;
                canvas.text(area.x + x[col], spot.mid_y(), fit(canvas, text, Face::body, width), Face::body, colour);
            };
            cell(0, std::to_string(i + 1), kMuted);
            cell(1, tip.hero, active ? kGold : kParchment);
            cell(2, tip.candidate, kParchment);
            cell(3, tip.slot, kMuted);
            cell(4, std::format("+{:.1f}", tip.gain), kGreen);
        }
        const auto& move = plan.moves[selected];
        const auto& tip = move.tip;
        const auto source = move.after ? std::format("After step {}  /  {}", move.after, tip.source) : "From " + tip.source;
        box(canvas, { area.x, area.y + 241, area.wide, 63 }, kCardFill, kBronzeDim);
        canvas.text(area.x + 12, area.y + 258, fit(canvas, source, Face::body, area.wide - 24), Face::body, kGold);
        const auto reason = tip.reason + "   /   Replaces " + tip.current;
        canvas.text(area.x + 12, area.y + 284, fit(canvas, reason, Face::body, area.wide - 24), Face::body, kParchment);
    }
    if (comparison.empty()) comparison = "Advisory only. Optimize compares equal priority with each hero in turn.";
    canvas.text(area.x, area.y + 322, fit(canvas, comparison, Face::small, area.wide), Face::small, kMuted);
}

void draw_gear(Canvas& canvas, bool local, const std::optional<std::vector<autopilot::GearTip>>& report,
               std::size_t page, int mouse_x, int mouse_y) {
    const Rect area = content_rect();
    const bool ready = local && report && !report->empty();
    canvas.text(area.x, area.y + 16, "GEAR INSPECTOR", Face::body, kGold);
    const auto control = [&](int index, std::string_view title, bool enabled) {
        const auto spot = gear_button(index);
        button(canvas, spot, title, "", index == 2 ? ButtonStyle::primary : ButtonStyle::normal, { spot.contains(mouse_x, mouse_y), enabled });
    };
    button(canvas, party_switch(), "Party gear", "", ButtonStyle::normal, { party_switch().contains(mouse_x, mouse_y), local });
    control(0, "Previous", ready && page > 0);
    control(1, "Next", ready && page + 1 < report->size());
    control(2, report ? "Rescan" : "Scan gear", local);
    if (!ready) {
        box(canvas, { area.x, area.y + 48, area.wide, 122 }, kCardFill, kBronzeDim);
        const auto prompt = !local ? "Available in offline games" : report ? "No qualifying upgrades found" : "Compare the party's gear";
        canvas.text(area.mid_x(), area.y + 88, prompt, Face::body, kGold, Align::centre);
        canvas.text(area.mid_x(), area.y + 124, "Scans bags and stashes. No items are moved.", Face::body, kMuted, Align::centre);
        return;
    }
    const auto& tip = (*report)[page];
    const auto& before = tip.before;
    const auto& after = tip.after;
    const auto title = std::format("{} / {}   {}   -   {}", page + 1, report->size(), tip.hero, tip.slot);
    canvas.text(area.x, area.y + 54, fit(canvas, title, Face::body, 390), Face::body, kParchment);
    const auto kind = tip.required ? std::format("Level {}", tip.required) : tip.merc ? "Merc estimate" : "Available now";
    canvas.text(area.right(), area.y + 54, std::format("{}   +{:.1f} score", kind, tip.gain), Face::body, kGreen, Align::right);
    const auto line = [&](int y, std::string_view key, std::string_view value, Colour colour) {
        caption(canvas, area.x + 12, area.y + y, key);
        canvas.text(area.x + 110, area.y + y, fit(canvas, value, Face::body, area.wide - 124), Face::body, colour);
    };
    box(canvas, { area.x, area.y + 71, area.wide, 78 }, kCardFill, kBronzeDim);
    line(87, "WORN", tip.current, kMuted);
    line(110, "COMPARE", tip.candidate, kGold);
    line(133, "SOURCE", tip.source, kParchment);
    const auto metric = [&](int cell, std::string_view name, int old, int now, std::string_view suffix = "", int rate = -1) {
        const Rect spot{ area.x + (cell / 4) * 220, area.y + 159 + (cell % 4) * 29, 212, 27 };
        if (cell % 2 == 0) canvas.fill(spot, kStone);
        canvas.text(spot.x + 6, spot.mid_y(), name, Face::small, kMuted);
        std::string change = std::format("{} > {}{}", old, now, suffix);
        int delta = now - old;
        if (rate >= 0 && before.ticks[std::size_t(rate)] && after.ticks[std::size_t(rate)]) {
            change += std::format("  {}>{}t", before.ticks[std::size_t(rate)], after.ticks[std::size_t(rate)]);
            delta = before.ticks[std::size_t(rate)] - after.ticks[std::size_t(rate)];
        }
        canvas.text(spot.right() - 6, spot.mid_y(), fit(canvas, change, Face::small, spot.wide - 18 - canvas.measure(name, Face::small)),
                    Face::small, delta > 0 ? kGreen : delta < 0 ? kRed : kParchment, Align::right);
    };
    metric(0, "Life", before.life, after.life);
    metric(1, "Defense", before.defense, after.defense);
    metric(2, "Skills", before.skills, after.skills);
    metric(3, "Magic find", before.find, after.find, "%");
    constexpr const char* elements[] = { "Fire", "Cold", "Lightning", "Poison" };
    for (std::size_t cell = 0; cell < 4; ++cell) metric(4 + int(cell), elements[cell], before.resist[cell], after.resist[cell], "%");
    constexpr const char* rates[] = { "FCR", "FHR", "IAS" };
    for (std::size_t cell = 0; cell < 3; ++cell) metric(8 + int(cell), rates[cell], before.speed[cell], after.speed[cell], "%", int(cell));
    metric(11, "Weapon avg", before.damage, after.damage);
    canvas.text(area.x, area.y + 293, tip.reason, Face::body, kGold);
    if (!tip.recipient.empty())
        canvas.text(area.right(), area.y + 293, fit(canvas, "Old item for " + tip.recipient, Face::body, 310), Face::body, kGreen, Align::right);
    const auto note = tip.merc ? "Mercenary item bonuses only. Check requirements and auras before swapping."
                               : "Snapshot only. Lower ticks (t) are faster. Rescan after gear changes.";
    canvas.text(area.x, area.y + 320, fit(canvas, note, Face::small, area.wide), Face::small, kMuted);
}

// --- Decision Inspector: the tab, and the pinned card ------------------------------------

using d2d::autopilot::DecisionReason;
using d2d::autopilot::DecisionTrace;
using d2d::autopilot::Severity;
using d2d::autopilot::Tone;

Colour tone_colour(Tone tone) {
    switch (tone) {
    case Tone::good: return kGreen;
    case Tone::busy: return kBlue;
    case Tone::caution: return kAmber;
    case Tone::critical: return kRed;
    case Tone::idle: break;
    }
    return kMuted;
}

Colour severity_colour(Severity severity) {
    switch (severity) {
    case Severity::caution: return kAmber;
    case Severity::critical: return kRed;
    case Severity::normal: break;
    }
    return kParchment;
}

// A state pill: a coloured dot and the state, in the state's colour.
int state_pill(Canvas& canvas, int x, int y, std::string_view state, Tone tone, int high = 28) {
    const Colour colour = tone_colour(tone);
    const int wide = canvas.measure(state, Face::body) + 34;
    const Rect pill{ x, y, wide, high };
    box(canvas, pill, kStone, colour);
    canvas.fill({ pill.x + 10, pill.mid_y() - 4, 8, 8 }, colour);
    canvas.text(pill.x + 24, pill.mid_y(), state, Face::body, colour);
    return wide;
}

// The trace as shown: while the bot is off or paused the brain's own words say so.
const DecisionTrace& trace_of(const Model& model) { return model.status.decision; }

// One reason row: a severity dot, the label, and the value aligned right.
void reason_row(Canvas& canvas, const Rect& row, const DecisionReason& reason, bool compact) {
    const Colour colour = severity_colour(reason.severity);
    if (reason.severity != Severity::normal) canvas.fill({ row.x, row.y + 1, 3, row.high - 2 }, colour);
    else canvas.fill({ row.x, row.y + 1, 3, row.high - 2 }, kBronzeDim);
    const int middle = row.mid_y();
    const auto value = fit(canvas, reason.value, Face::body, row.wide / 2);
    const int value_w = canvas.measure(value, Face::body);
    canvas.text(row.right() - 12, middle, value, Face::body, colour, Align::right);
    canvas.text(row.x + 14, middle, fit(canvas, reason.label, compact ? Face::small : Face::body, row.wide - 36 - value_w),
                compact ? Face::small : Face::body, reason.severity == Severity::normal ? kParchment : colour);
}

struct InspectorParts {
    Rect head;          // title and Pin Overlay
    Rect pin;
    Rect summary;       // objective and state
    Rect reasons;
    Rect next;
    Rect history;
};

InspectorParts inspector_parts() {
    InspectorParts parts;
    const Rect content = content_rect();
    parts.head = { content.x, content.y, content.wide, 34 };
    parts.pin = { content.right() - 170, content.y, 170, 34 };
    parts.summary = { content.x, parts.head.bottom() + 12, content.wide, 50 };
    const int bottom_h = 50;
    parts.history = { content.x, content.bottom() - bottom_h, content.wide, bottom_h };
    const int middle_top = parts.summary.bottom() + 12;
    const int middle_bottom = parts.history.y - 12;
    const int gap = 16;
    const int reasons_w = 372;
    parts.reasons = { content.x, middle_top, reasons_w, middle_bottom - middle_top };
    parts.next = { parts.reasons.right() + gap, middle_top, content.right() - parts.reasons.right() - gap, middle_bottom - middle_top };
    return parts;
}

constexpr int kReasonRows = 6;

void draw_inspector(Canvas& canvas, const Model& model, bool pinned, int mouse_x, int mouse_y) {
    const InspectorParts parts = inspector_parts();
    const DecisionTrace& trace = trace_of(model);

    canvas.text(parts.head.x, parts.head.mid_y(), "AUTOPILOT - DECISION INSPECTOR", Face::body, kGold);
    button(canvas, parts.pin, pinned ? "Unpin Overlay" : "Pin Overlay", "", pinned ? ButtonStyle::active : ButtonStyle::normal,
           { parts.pin.contains(mouse_x, mouse_y), true });

    // Objective and state.
    box(canvas, parts.summary, kCardFill, kBronzeDim);
    accent(canvas, parts.summary, tone_colour(trace.tone));
    caption(canvas, parts.summary.x + 18, parts.summary.mid_y() - 11, "OBJECTIVE");
    canvas.text(parts.summary.x + 18, parts.summary.mid_y() + 10, fit(canvas, trace.objective, Face::body, parts.summary.wide / 2 - 30), Face::body, kParchment);
    const int state_w = canvas.measure(trace.state, Face::body) + 34;
    caption(canvas, parts.summary.right() - 18 - state_w, parts.summary.mid_y() - 11, "STATE");
    state_pill(canvas, parts.summary.right() - 18 - state_w, parts.summary.mid_y() - 2, trace.state, trace.tone, 26);

    // Reasons.
    box(canvas, parts.reasons, kCardFill, kBronzeDim);
    caption(canvas, parts.reasons.x + 16, parts.reasons.y + 18, "REASON");
    canvas.fill({ parts.reasons.x + 12, parts.reasons.y + 32, parts.reasons.wide - 24, 1 }, kBronzeDim);
    if (trace.reasons.empty()) {
        canvas.text(parts.reasons.x + 16, parts.reasons.y + 56, "Nothing decided yet.", Face::body, kMuted);
    } else {
        const int rows = std::min(kReasonRows, int(trace.reasons.size()));
        const int top = parts.reasons.y + 40;
        const int pitch = std::min(34, (parts.reasons.bottom() - 8 - top) / std::max(rows, 1));
        for (int index = 0; index < rows; ++index) {
            const Rect row{ parts.reasons.x + 10, top + index * pitch, parts.reasons.wide - 20, pitch - 4 };
            if (index % 2 == 1) canvas.fill(row, kStone, 160);
            reason_row(canvas, row, trace.reasons[std::size_t(index)], false);
        }
    }

    // Next action.
    box(canvas, parts.next, kCardFill, kGoldEdge);
    accent(canvas, parts.next, kGoldEdge);
    caption(canvas, parts.next.x + 18, parts.next.y + 18, "NEXT ACTION");
    const int width = parts.next.wide - 36;
    const auto lines = wrap(canvas, trace.next_action, Face::body, width);
    for (int i = 0; i < std::min(3, int(lines.size())); ++i) {
        auto line = lines[std::size_t(i)];
        if (i == 2 && lines.size() > 3) line += "...";
        canvas.text(parts.next.x + 18, parts.next.y + 48 + 22 * i, fit(canvas, line, Face::body, width), Face::body, kGold);
    }
    const int footer = parts.next.bottom() - 40;
    canvas.fill({ parts.next.x + 18, footer - 14, width, 1 }, kBronzeDim);
    const auto about = std::format("{}  -  {}  -  Lvl {}", model.status.mode == Mode::farming ? "Farming" : "Leveling",
                                   d2d::autopilot::difficulty_label(model.status.difficulty), model.status.character_level);
    canvas.text(parts.next.x + 18, footer, fit(canvas, about, Face::small, width), Face::small, kMuted);
    canvas.text(parts.next.x + 18, footer + 22, pinned ? "Overlay pinned" : "Pin for a live view during play", Face::small, kFaint);

    // Recent transitions.
    box(canvas, parts.history, kStone, kBronzeDim);
    caption(canvas, parts.history.x + 16, parts.history.mid_y(), "RECENT");
    int x = parts.history.x + 16 + canvas.measure("RECENT", Face::small) + 20;
    const auto& history = trace.history;
    if (history.empty()) canvas.text(x, parts.history.mid_y(), "No decisions yet", Face::small, kFaint);
    // Keep the newest transitions when the full history is wider than the strip.
    std::size_t first = history.size();
    int remaining = parts.history.right() - 12 - x;
    while (first > 0) {
        const int gap = first == history.size() ? 0 : 16 + canvas.measure(">", Face::body);
        remaining -= canvas.measure(history[first - 1].state, Face::body) + 22 + gap;
        if (remaining < 0) break;
        --first;
    }
    for (std::size_t index = first; index < history.size(); ++index) {
        const bool current = index + 1 == history.size();
        const std::string& state = history[index].state;
        const int wide = canvas.measure(state, Face::body) + 22;
        if (x + wide > parts.history.right() - 12) break;
        const Rect chip{ x, parts.history.mid_y() - 13, wide, 26 };
        box(canvas, chip, current ? Colour{ 48, 40, 24 } : kCardFill, current ? kGoldEdge : kBronzeDim);
        canvas.text(chip.mid_x(), chip.mid_y(), state, Face::body, current ? kGold : kMuted, Align::centre);
        x += wide;
        if (!current) {
            canvas.text(x + 8, parts.history.mid_y(), ">", Face::body, kFaint);
            x += 8 + canvas.measure(">", Face::body) + 8;
        }
    }
}

// The pinned card: on the right, below the status box (kStatus bottom = 138), well above the mana orb.
constexpr Rect kInspectorCard{ 800 - 14 - 290, 146, 290, 0 };
constexpr int kCardReasonRows = 4;
constexpr int kCardRowH = 24;
constexpr int kCardNextLineH = 15;

// How many lines the card's next action takes (at most 2, as drawn).
int card_next_lines(const Canvas& canvas, const DecisionTrace& trace) {
    const int lines = int(wrap(canvas, trace.next_action, Face::small, kInspectorCard.wide - 28).size());
    return std::clamp(lines, 1, 2);
}

// Height follows the content: header, objective, state, reason rows, the next action's lines,
// then the Unpin / Panel buttons just below them with a small gap and bottom padding.
Rect card_rect(const DecisionTrace& trace, int next_lines) {
    const int rows = std::clamp(int(trace.reasons.size()), 1, kCardReasonRows);
    const int lines = std::clamp(next_lines, 1, 2);
    const int last_line = 113 + rows * kCardRowH + 8 + 18 + (lines - 1) * kCardNextLineH;   // centre of the last next-action line
    const int button_top = last_line + 7 + 10;
    const int high = button_top + 24 + 8;
    return { kInspectorCard.x, kInspectorCard.y, kInspectorCard.wide, high };
}

struct CardParts { Rect card, unpin, panel; };

CardParts card_parts(const DecisionTrace& trace, int next_lines) {
    CardParts parts;
    parts.card = card_rect(trace, next_lines);
    const int button_wide = 78, button_high = 24;
    parts.panel = { parts.card.right() - 10 - button_wide, parts.card.bottom() - 6 - button_high, button_wide, button_high };
    parts.unpin = { parts.panel.x - 8 - button_wide, parts.panel.y, button_wide, button_high };
    return parts;
}

void draw_card(Canvas& canvas, const Model& model, int mouse_x, int mouse_y) {
    const DecisionTrace& trace = trace_of(model);
    const CardParts parts = card_parts(trace, card_next_lines(canvas, trace));
    const Rect card = parts.card;
    box(canvas, card, kInk, kBronze, 215);
    canvas.frame({ card.x + 2, card.y + 2, card.wide - 4, card.high - 4 }, kBronzeDim);
    accent(canvas, card, tone_colour(trace.tone));
    int y = card.y + 20;
    canvas.text(card.x + 14, y, "AUTOPILOT - DECISION INSPECTOR", Face::small, kGold);
    canvas.fill({ card.x + 10, card.y + 34, card.wide - 20, 1 }, kBronzeDim);

    y = card.y + 40 + 11;
    caption(canvas, card.x + 14, y, "Objective:");
    const int label_w = canvas.measure("Objective:", Face::small);
    canvas.text(card.x + 14 + label_w + 8, y, fit(canvas, trace.objective, Face::body, card.wide - 36 - label_w - 8), Face::body, kParchment);
    y += 26;
    caption(canvas, card.x + 14, y, "State:");
    state_pill(canvas, card.x + 14 + label_w + 8, y - 11, trace.state, trace.tone, 22);

    y += 24;
    caption(canvas, card.x + 14, y, "Reason:");
    y += 12;
    const int rows = std::min(kCardReasonRows, int(trace.reasons.size()));
    for (int index = 0; index < rows; ++index) {
        const Rect row{ card.x + 14, y + index * kCardRowH, card.wide - 24, kCardRowH - 2 };
        reason_row(canvas, row, trace.reasons[std::size_t(index)], true);
    }
    y += std::max(rows, 1) * kCardRowH + 8;
    caption(canvas, card.x + 14, y, "Next action:");
    y += 18;
    const auto lines = wrap(canvas, trace.next_action, Face::small, card.wide - 28);
    for (std::size_t i = 0; i < lines.size() && i < 2; ++i) {
        auto line = lines[i];
        if (i == 1 && lines.size() > 2) line += "...";
        canvas.text(card.x + 14, y, fit(canvas, line, Face::small, card.wide - 28), Face::small, kGold);
        y += kCardNextLineH;
    }
    button(canvas, parts.unpin, "Unpin", "", ButtonStyle::normal, { parts.unpin.contains(mouse_x, mouse_y), true });
    button(canvas, parts.panel, "Panel", "", ButtonStyle::normal, { parts.panel.contains(mouse_x, mouse_y), true });
}

}  // namespace

Rect farm_rect(int index, int count) {
    const Rect list = farming_parts().list;
    constexpr int inset = 12, gap_x = 14, gap_y = 6;
    const int rows = std::max(5, count / 2 + count % 2);
    const int column = index / rows, row = index % rows;
    const int width = (list.wide - 2 * inset - gap_x) / 2;
    // Keep the original five-row spacing. Denser lists share the inset height evenly.
    const int pitch = rows == 5 ? 44 : (list.high - 2 * inset + gap_y) / rows;
    return { list.x + inset + column * (width + gap_x), list.y + inset + row * pitch, width, pitch - gap_y };
}

void Panel::optimize_gear(const std::function<autopilot::PartyPlan(std::string_view)>& scan) {
    // Hero and hireling scores use different scales. Compare the unweighted hero
    // total first, breaking ties with hireling gain. Exact ties keep the first plan.
    const auto score = [](const autopilot::PartyPlan& plan) {
        std::pair<double, double> totals{};
        for (const auto& move : plan.moves) {
            if (move.tip.merc) totals.second += move.tip.gain;
            else totals.first += move.tip.gain;
        }
        return totals;
    };
    auto equal = scan({});
    if (equal.heroes.size() < 2 || equal.moves.empty()) {
        set_plan(std::move(equal));
        return;
    }
    const auto baseline = score(equal);
    auto best = baseline;
    // Keep the equal roster stable while replacing the winner. Never splice steps
    // across scans: a displaced item's prerequisite belongs to its original plan.
    std::optional<autopilot::PartyPlan> winner;
    for (const auto& hero : equal.heroes) {
        auto candidate = scan(hero);
        const auto gains = score(candidate);
        if (gains > best) {
            best = gains;
            winner = std::move(candidate);
        }
    }
    set_plan(winner ? std::move(*winner) : std::move(equal));
    comparison_ = std::format("Advisory   /   Equal vs best   /   Heroes {:.1f} to {:.1f}   /   Mercs {:.1f} to {:.1f}",
                              baseline.first, best.first, baseline.second, best.second);
}

Rect compact_rect(const Model& model) {
    if (model.status.enabled) return lowered(kStatus, model);
    return lowered({ model.party_available ? kPartyEnd : kLeftEdge, 46, 120, 23 }, model);
}
Rect panel_rect() { return kPanel; }

Rect inspector_rect() { return kInspectorCard; }

Rect tab_rect(int index) {
    const int span = kPanel.wide - 2 * kPad;
    const int tab_w = (span - (kTabCount - 1) * kTabGap) / kTabCount;
    return { kPanel.x + kPad + index * (tab_w + kTabGap), kTabTop, tab_w, kTabH };
}

void Panel::draw(Canvas& canvas, const Model& model) const {
    if (!model.local_game && !model.status.enabled) return;
    if (!expanded_) {
        draw_compact(canvas, model, mouse_x_, mouse_y_);
        if (live_ || (model.recap && model.recap->commentary.enabled())) draw_live(canvas, model, live_);
        if (pinned_) {
            card_next_lines_ = card_next_lines(canvas, model.status.decision);   // hit tests use the height as drawn
            draw_card(canvas, model, mouse_x_, mouse_y_);
        }
        return;
    }
    // Dim the world behind the panel a little so it reads as a window.
    canvas.fill(kPanel, kInk, 236);
    canvas.frame(kPanel, kBronze);
    canvas.frame({ kPanel.x + 3, kPanel.y + 3, kPanel.wide - 6, kPanel.high - 6 }, kBronzeDim);
    draw_header(canvas, model, mouse_x_, mouse_y_);
    draw_tabs(canvas, tab_, mouse_x_, mouse_y_);
    switch (tab_) {
    case Tab::overview: draw_overview(canvas, model, mouse_x_, mouse_y_); break;
    case Tab::farming: draw_farming(canvas, model, mouse_x_, mouse_y_); break;
    case Tab::builds: draw_builds(canvas, model, mouse_x_, mouse_y_); break;
    case Tab::party: draw_party(canvas, model, mouse_x_, mouse_y_, meters_, meter_view_, hall_view_); break;
    case Tab::grail: draw_grail(canvas, model, grail_, mouse_x_, mouse_y_); break;
    case Tab::statistics: draw_statistics(canvas, model, stats_view_, stats_page_, mouse_x_, mouse_y_, live_, chapter_); break;
    case Tab::loot:
        if (crafts_ && model.local_game) draw_crafts(canvas, *crafts_, recipe_, rune_base_, mouse_x_, mouse_y_);
        else if (filter_draft_) draw_filter(canvas, *filter_draft_, filter_failed_, mouse_x_, mouse_y_);
        else draw_loot(canvas, model, loot_only_, loot_page_, mouse_x_, mouse_y_);
        break;
    case Tab::gear:
        if (model.local_game && plan_) draw_plan(canvas, *plan_, selected_, comparison_, mouse_x_, mouse_y_);
        else draw_gear(canvas, model.local_game, gear_, gear_page_, mouse_x_, mouse_y_);
        break;
    case Tab::inspector: draw_inspector(canvas, model, pinned_, mouse_x_, mouse_y_); break;
    }
    draw_footer(canvas);
}

bool Panel::covers(int x, int y, const Model& model) const {
    if (!model.local_game && !model.status.enabled) return false;
    if (expanded_) return kPanel.contains(x, y);
    if (pinned_ && card_rect(model.status.decision, card_next_lines_).contains(x, y)) return true;
    return compact_rect(model).contains(x, y);
}

Action Panel::press(int x, int y, const Model& model, d2d::autopilot::Brain& brain, bool& taken) {
    taken = false;
    if (!model.local_game && !model.status.enabled) return Action::none;
    if (!expanded_) {
        if (pinned_) {
            const CardParts card = card_parts(model.status.decision, card_next_lines_);
            if (card.card.contains(x, y)) {
                taken = true;
                if (card.unpin.contains(x, y)) pinned_ = false;
                if (card.panel.contains(x, y)) show(Tab::inspector);
                return Action::none;   // anywhere else on the card is taken too, and does nothing
            }
        }
        if (!covers(x, y, model)) return Action::none;
        taken = true;
        if (model.status.enabled && lowered(kStatusPause, model).contains(x, y)) return Action::toggle_pause;
        expanded_ = true;   // anywhere else on it opens the panel
        return Action::none;
    }
    if (!kPanel.contains(x, y)) {   // a click outside closes the panel and goes no further
        collapse();
        taken = true;
        return Action::none;
    }
    taken = true;
    if (close_rect().contains(x, y)) { collapse(); return Action::none; }
    if (header_toggle_rect().contains(x, y)) {
        if (!model.status.enabled) return model.local_game ? Action::toggle_enabled : Action::none;
        return Action::toggle_enabled;
    }
    for (int index = 0; index < kTabCount; ++index)
        if (tab_rect(index).contains(x, y)) { show(kTabs[index].tab); return Action::none; }
    switch (tab_) {
    case Tab::overview: return press_overview(x, y, model, brain);
    case Tab::farming: press_farming(x, y, model, brain); break;
    case Tab::builds: press_builds(x, y, brain); break;
    case Tab::party:
        if (model.party_available && meters_button().contains(x, y)) { meters_ = !meters_; return Action::none; }
        if (model.party_available && meters_)
            for (int index = 0; index < int(std::size(kMeters)); ++index)
                if (meters_button(index + 1).contains(x, y)) { meter_view_ = index; return Action::none; }
        if (model.party_available && meters_ && meter_view_ == 4 && model.hall)
            for (int index = 0; index < int(std::size(kHallPages)); ++index)
                if (hall_button(index).contains(x, y)) { hall_view_ = index; return Action::none; }
        return press_party(x, y, model);
    case Tab::grail: press_grail(x, y, model, grail_); break;
    case Tab::statistics:
        for (int index = 0; index < int(std::size(kViews)); ++index)
            if (view_button(index, model).contains(x, y)) { stats_view_ = index; stats_page_ = index == kBossView ? model.status.difficulty : 0; }
        if (stats_view_ == kRecapView && model.recap && model.statistics && highlights_button(model).contains(x, y)) {
            stats_view_ = kHighlights;
            stats_page_ = 0;
            return Action::none;
        }
        if (stats_view_ == kHighlights) {
            if (recap_button(0, model).contains(x, y)) { stats_view_ = kRecapView; stats_page_ = 0; }
            else if (model.expeditions && !model.expeditions->history().empty()) {
                if (recap_button(1, model).contains(x, y)) stats_page_ = 0;
                if (recap_button(3, model).contains(x, y)) --stats_page_;
                if (recap_button(4, model).contains(x, y)) ++stats_page_;
                stats_page_ = std::clamp(stats_page_, 0, int(model.expeditions->history().size()) - 1);
            }
            return Action::none;
        }
        if (stats_view_ == kJourneyView && model.journey) {
            for (int index = 0; index < int(std::size(kChapters)); ++index)
                if (chapter_button(model, index).contains(x, y)) { chapter_ = Chapter(index); stats_page_ = 0; }
            if (recap_button(0, model).contains(x, y)) stats_page_ = 0;
            if (recap_button(3, model).contains(x, y)) --stats_page_;
            if (recap_button(4, model).contains(x, y)) ++stats_page_;
            stats_page_ = std::clamp(stats_page_, 0, last_chapter_page(*model.journey, chapter_));
        }
        if (stats_view_ == kBossView && model.journey) {
            for (int index = 0; index < 3; ++index)
                if (difficulty_button(model, index).contains(x, y)) stats_page_ = index;
        }
        if (stats_view_ == kRecapView && model.recap && model.statistics) {
            if (recap_button(0, model).contains(x, y)) {
                stats_page_ = 0;
                return Action::toggle_mark;
            }
            if (director_button(model).contains(x, y)) return Action::toggle_director;
            if (recap_button(1, model).contains(x, y)) live_ = !live_;
            if (recap_button(2, model).contains(x, y)) return Action::toggle_commentary;
            if (recap_button(3, model).contains(x, y)) --stats_page_;
            if (recap_button(4, model).contains(x, y)) ++stats_page_;
            stats_page_ = std::clamp(stats_page_, 0, recap_last(*model.recap));
        }
        if (stats_view_ >= 2 && stats_view_ <= 4 && model.statistics) {
            const auto parts = loot_parts();
            if (parts.newer.contains(x, y)) --stats_page_;
            if (parts.older.contains(x, y)) ++stats_page_;
            stats_page_ = std::clamp(stats_page_, 0, stats_pages(*model.statistics, stats_view_) - 1);
        }
        break;
    case Tab::loot:
        if (crafts_ && model.local_game) {
            const auto previous = recipe_;
            const bool toggle = recipe_switch().contains(x, y);
            if (craft_control(0).contains(x, y) && recipe_ > 0) --recipe_;
            if (craft_control(1).contains(x, y) && recipe_ + 1 < crafts_->options.size()) ++recipe_;
            if (previous != recipe_) rune_base_ = 0;
            if ((toggle || craft_control(2).contains(x, y)) && model.scan_crafts) {
                crafts_ = model.scan_crafts(toggle ? !crafts_->words : crafts_->words);
                recipe_ = rune_base_ = 0;
            }
            if (crafts_->words && recipe_ < crafts_->options.size() && base_button().contains(x, y)) {
                const auto count = crafts_->options[recipe_].bases.size();
                if (count) rune_base_ = (rune_base_ + 1) % count;
            }
            if (craft_control(3).contains(x, y)) crafts_.reset();
        } else if (crafts_button().contains(x, y) && model.local_game && model.scan_crafts && !filter_draft_) {
            crafts_ = model.scan_crafts(false);
            recipe_ = rune_base_ = 0;
        } else if (filter_draft_) press_filter(x, y, filter_draft_, filter_failed_);
        else if (filter_button().contains(x, y)) {
            filter_draft_ = autopilot::loot_filter();
            filter_failed_ = false;
        } else press_loot(x, y, model, loot_only_, loot_page_);
        break;
    case Tab::gear:
        if (!model.local_game) break;
        if (party_switch().contains(x, y)) {
            if (!plan_) return Action::plan_gear;
            plan_.reset();
            break;
        }
        if (plan_) {
            if (optimize_button().contains(x, y) && plan_->heroes.size() > 1) return Action::optimize_gear;
            if (priority_button().contains(x, y) && !plan_->heroes.empty()) {
                auto& heroes = plan_->heroes;
                auto chosen = std::ranges::find(heroes, plan_->priority);
                if (chosen == heroes.end()) chosen = heroes.begin();
                else ++chosen;
                plan_->priority = chosen == heroes.end() ? "" : *chosen;
                return Action::plan_gear;
            }
            if (gear_button(2).contains(x, y)) return Action::plan_gear;
            if (gear_button(0).contains(x, y) && selected_) --selected_;
            if (gear_button(1).contains(x, y) && selected_ + 1 < plan_->moves.size()) ++selected_;
            const auto start = selected_ / kPlanRows * kPlanRows;
            for (std::size_t i = 0; i < kPlanRows && start + i < plan_->moves.size(); ++i)
                if (move_row(i).contains(x, y)) selected_ = start + i;
            break;
        }
        if (gear_button(2).contains(x, y)) return Action::scan_gear;
        if (gear_button(0).contains(x, y) && gear_page_) --gear_page_;
        if (gear_button(1).contains(x, y) && gear_ && gear_page_ + 1 < gear_->size()) ++gear_page_;
        break;
    case Tab::inspector:
        if (inspector_parts().pin.contains(x, y)) pinned_ = !pinned_;
        break;
    }
    return Action::none;
}

}  // namespace d2d::client::autopilot_ui

namespace d2d::client {

std::string_view build_name(d2d::autopilot::Build build, int character_class) {
    constexpr std::string_view leveling[] = { "Jab", "Fire Bolt", "Teeth", "Holy Fire / Zeal", "Bash", "Fissure", "Wake of Fire" };
    constexpr std::string_view endgame[] = { "Lightning Fury", "Frozen Orb", "Skeletons", "Blessed Hammer", "War Cry", "Tornado", "Lightning Sentry" };
    using d2d::autopilot::Build;
    if (build == Build::automatic) return "Auto";
    if (character_class < 0 || character_class >= int(std::size(leveling))) return "Unknown";
    return build == Build::leveling ? leveling[character_class] : endgame[character_class];
}

}  // namespace d2d::client
