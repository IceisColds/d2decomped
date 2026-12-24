#include "autopilot/panel.hpp"

#include "autopilot/hud.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <string>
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

// The compact bar: under the Party button (80, 46, 155 x 23), clear of the monster bar at the top.
constexpr int kCompactX = 80, kCompactY = 76, kCompactH = 36;
// The expanded panel, centred, above the bottom control bar.
constexpr Rect kPanel{ 50, 22, 700, 524 };
constexpr int kPad = 24;                          // the panel's inner margin
constexpr int kHeaderBottom = kPanel.y + 66;      // title row
constexpr int kTabTop = kHeaderBottom + 12, kTabH = 40, kTabGap = 16;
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
    { Tab::more, "More" },
};
constexpr int kTabCount = int(std::size(kTabs));

constexpr Rect content_rect() {
    return { kPanel.x + kPad, kContentTop, kPanel.w - 2 * kPad, kFooterTop - 12 - kContentTop };
}

// --- small drawing helpers ---------------------------------------------------

void box(Canvas& canvas, const Rect& rect, Colour fill, Colour edge, int alpha = 255) {
    canvas.fill(rect, fill, alpha);
    canvas.frame(rect, edge);
}

// A thin gold bar down a card's left edge, for the selected or active thing.
void accent(Canvas& canvas, const Rect& rect, Colour colour) {
    canvas.fill({ rect.x + 1, rect.y + 1, 3, rect.h - 2 }, colour);
}

enum class ButtonStyle { normal, primary, danger, active };

struct ButtonLook {
    bool hover = false;
    bool enabled = true;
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
        canvas.text(rect.mid_x(), rect.mid_y(), label, Face::body, text, Align::centre);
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
        cut.pop_back();
        while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80) cut.pop_back();
    }
    while (!cut.empty() && cut.back() == ' ') cut.pop_back();
    return cut + "...";
}

// Word-wraps `value` into lines no wider than `width`.
std::vector<std::string> wrap(const Canvas& canvas, std::string_view value, Face face, int width) {
    std::vector<std::string> lines;
    std::string line;
    std::size_t at = 0;
    while (at < value.size()) {
        const std::size_t space = value.find(' ', at);
        const std::string_view word = value.substr(at, space == std::string_view::npos ? std::string_view::npos : space - at);
        std::string trial = line.empty() ? std::string(word) : line + " " + std::string(word);
        if (!line.empty() && canvas.measure(trial, face) > width) {
            lines.push_back(std::move(line));
            line = std::string(word);
        } else {
            line = std::move(trial);
        }
        if (space == std::string_view::npos) break;
        at = space + 1;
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
    if (key == "cows") return "Act 1 Portal";
    return "";
}

// --- compact bar -----------------------------------------------------------------

struct CompactParts {
    Rect bar, pause, panel;
};

int compact_width(const Canvas& canvas, const Model& model) {
    const State state = state_of(model);
    int width = 14 + 16 + canvas.measure("Autopilot", Face::body) + 10 + canvas.measure(state_word(state), Face::body) + 12;
    if (model.status.enabled) {
        const std::string detail = std::format("{}   -   {}", mode_word(model.status.mode),
                                               model.area.empty() ? std::string(d2d::autopilot::difficulty_label(model.status.difficulty)) : model.area);
        width += canvas.measure(detail, Face::small) + 18 + 92 + 8;
    } else {
        width += canvas.measure(state == State::unavailable ? "Local games only" : "F10 to start", Face::small) + 18;
    }
    return std::max(300, width + 96 + 10);
}

CompactParts compact_parts(int width) {
    CompactParts parts;
    parts.bar = { kCompactX, kCompactY, width, kCompactH };
    parts.panel = { parts.bar.right() - 10 - 96, parts.bar.y + 5, 96, kCompactH - 10 };
    parts.pause = { parts.panel.x - 8 - 92, parts.bar.y + 5, 92, kCompactH - 10 };
    return parts;
}

void draw_compact(Canvas& canvas, const Model& model, int mouse_x, int mouse_y) {
    const CompactParts parts = compact_parts(compact_width(canvas, model));
    const State state = state_of(model);
    box(canvas, parts.bar, kInk, state == State::running ? kBronze : kBronzeDim, 225);
    accent(canvas, parts.bar, state_colour(state));
    const int middle = parts.bar.mid_y();
    int x = parts.bar.x + 14;
    canvas.fill({ x, middle - 4, 8, 8 }, state_colour(state));
    x += 16;
    x += canvas.text(x, middle, "Autopilot", Face::body, kGold) + 10;
    x += canvas.text(x, middle, state_word(state), Face::body, state_colour(state)) + 12;
    const int limit = (model.status.enabled ? parts.pause.x : parts.panel.x) - 12;
    if (model.status.enabled) {
        const std::string detail = std::format("{}   -   {}", mode_word(model.status.mode),
                                               model.area.empty() ? std::string(d2d::autopilot::difficulty_label(model.status.difficulty)) : model.area);
        canvas.text(x, middle, fit(canvas, detail, Face::small, limit - x), Face::small, kParchment);
        button(canvas, parts.pause, model.status.paused ? "Resume" : "Pause", "", ButtonStyle::normal,
               { parts.pause.contains(mouse_x, mouse_y), true });
    } else {
        canvas.text(x, middle, fit(canvas, state == State::unavailable ? "Local games only" : "F10 to start", Face::small, limit - x),
                    Face::small, kMuted);
    }
    button(canvas, parts.panel, "Panel", "", ButtonStyle::normal, { parts.panel.contains(mouse_x, mouse_y), true });
}

// --- expanded panel: frame -------------------------------------------------------

Rect close_rect() { return { kPanel.right() - kPad - 104, kPanel.y + 16, 104, 34 }; }
Rect header_toggle_rect() { return { close_rect().x - 12 - 150, kPanel.y + 16, 150, 34 }; }

void draw_header(Canvas& canvas, const Model& model, int mouse_x, int mouse_y) {
    const State state = state_of(model);
    canvas.text(kPanel.x + kPad, kPanel.y + 33, "AUTOPILOT", Face::title, kGold);
    const int title_w = canvas.measure("AUTOPILOT", Face::title);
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
    canvas.fill({ kPanel.x + kPad, kHeaderBottom, kPanel.w - 2 * kPad, 1 }, kBronzeDim);
}

void draw_tabs(Canvas& canvas, Tab current, int mouse_x, int mouse_y) {
    for (int index = 0; index < kTabCount; ++index) {
        const Rect rect = tab_rect(index);
        const bool selected = kTabs[index].tab == current;
        const bool hover = rect.contains(mouse_x, mouse_y);
        box(canvas, rect, selected ? Colour{ 48, 40, 24 } : hover ? kHover : kStone, selected ? kGoldEdge : kBronzeDim);
        canvas.text(rect.mid_x(), rect.mid_y(), kTabs[index].label, Face::body, selected ? kGold : hover ? kParchment : kMuted, Align::centre);
        if (selected) canvas.fill({ rect.x + 10, rect.bottom() - 3, rect.w - 20, 2 }, kGoldEdge);
    }
}

void draw_footer(Canvas& canvas) {
    canvas.fill({ kPanel.x + kPad, kFooterTop, kPanel.w - 2 * kPad, 1 }, kBronzeDim);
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
    Rect start, pause, stop;
    Rect leveling, farming;
    Rect stats;
};

OverviewParts overview_parts() {
    OverviewParts parts;
    const Rect content = content_rect();
    parts.banner = { content.x, content.y, content.w, 62 };
    const int top = parts.banner.bottom() + 16;
    const int stats_h = 58;
    parts.stats = { content.x, content.bottom() - stats_h, content.w, stats_h };
    const int cards_bottom = parts.stats.y - 16;
    const int gap = 18;
    const int left_w = 372;
    parts.now = { content.x, top, left_w, cards_bottom - top };
    parts.controls = { parts.now.right() + gap, top, content.right() - parts.now.right() - gap, cards_bottom - top };
    const int inner = 16;
    const int bw = parts.controls.w - 2 * inner;
    const int bh = 38;
    parts.start = { parts.controls.x + inner, parts.controls.y + 38, bw, bh };
    parts.pause = { parts.start.x, parts.start.bottom() + 10, (bw - 12) / 2, bh };
    parts.stop = { parts.pause.right() + 12, parts.pause.y, parts.start.right() - parts.pause.right() - 12, bh };
    const int mode_w = (bw - 12) / 2;
    parts.leveling = { parts.start.x, parts.controls.bottom() - 16 - bh, mode_w, bh };
    parts.farming = { parts.leveling.right() + 12, parts.leveling.y, parts.start.right() - parts.leveling.right() - 12, bh };
    return parts;
}

void stat_cell(Canvas& canvas, const Rect& cell, std::string_view label, const std::string& value, Colour colour) {
    caption(canvas, cell.x + 14, cell.y + 12, label);
    canvas.text(cell.x + 14, cell.y + 33, fit(canvas, value, Face::body, cell.w - 28), Face::body, colour);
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
    canvas.text(parts.banner.x + 18, parts.banner.y + 41, fit(canvas, goal, Face::body, parts.banner.w - 36), Face::body, kParchment);

    // Now: live status.
    box(canvas, parts.now, kCardFill, kBronzeDim);
    caption(canvas, parts.now.x + 16, parts.now.y + 18, "RIGHT NOW");
    const int col_w = (parts.now.w - 32) / 2;
    const Rect left{ parts.now.x + 2, parts.now.y + 34, col_w + 14, 54 };
    const Rect right{ parts.now.x + col_w + 16, parts.now.y + 34, col_w + 14, 54 };
    constexpr int pitch = 54;
    const auto cell = [&](const Rect& base, int row) { return Rect{ base.x, base.y + row * pitch, base.w, 50 }; };
    stat_cell(canvas, cell(left, 0), "DOING", status.enabled ? std::string(phase_word(status.phase)) : std::string("-"), kParchment);
    stat_cell(canvas, cell(right, 0), "MODE", std::string(mode_word(status.mode)), kParchment);
    stat_cell(canvas, cell(left, 1), "AREA", model.area.empty() ? "-" : model.area, kParchment);
    stat_cell(canvas, cell(right, 1), "DIFFICULTY", std::format("{}  -  Lvl {}", d2d::autopilot::difficulty_label(status.difficulty), status.character_level), kParchment);
    stat_cell(canvas, cell(left, 2), "FARM TARGET", std::string(d2d::autopilot::farm_name(status.farm_target)),
              status.mode == Mode::farming ? kGold : kMuted);
    stat_cell(canvas, cell(right, 2), "BUILD", status.build == Build::automatic ? std::format("Auto (from Lvl {})", d2d::autopilot::kEndgameLevel)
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
    const int cw = parts.stats.w / cells;
    const std::string values[] = { std::to_string(status.runs), std::to_string(status.deaths), std::to_string(status.chickens),
                                   std::to_string(status.notable_stashed) };
    constexpr std::string_view labels[] = { "RUNS FINISHED", "DEATHS", "EMERGENCY EXITS", "NOTABLE ITEMS STASHED" };
    for (int index = 0; index < cells; ++index) {
        const Rect c{ parts.stats.x + index * cw, parts.stats.y, cw, parts.stats.h };
        if (index > 0) canvas.fill({ c.x, c.y + 12, 1, c.h - 24 }, kBronzeDim);
        caption(canvas, c.x + 16, c.y + 16, labels[index]);
        canvas.text(c.x + 16, c.y + 39, values[index], Face::body, index == 1 && status.deaths > 0 ? kRed : kParchment);
    }
}

Action press_overview(int x, int y, const Model& model, bool& taken) {
    const OverviewParts parts = overview_parts();
    auto& status = model.status;
    if (parts.start.contains(x, y)) {
        if (!status.enabled) return model.local_game ? Action::toggle_enabled : Action::none;
        return Action::toggle_pause;
    }
    if (status.enabled && parts.leveling.contains(x, y)) { taken = true; return Action::none; }
    if (status.enabled && parts.farming.contains(x, y)) { taken = true; return Action::none; }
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
    const int mw = (content.w - 16) / 2;
    parts.leveling = { content.x, content.y + 24, mw, 46 };
    parts.farming = { parts.leveling.right() + 16, parts.leveling.y, content.right() - parts.leveling.right() - 16, 46 };
    parts.list = { content.x, parts.leveling.bottom() + 40, content.w, content.bottom() - parts.leveling.bottom() - 40 };
    return parts;
}

// Target rows: two columns, five rows, generous height.
Rect farm_rect(int index) {
    const FarmingParts parts = farming_parts();
    const int gap_x = 14, inset = 12, h = 38;
    const int w = (parts.list.w - 2 * inset - gap_x) / 2;
    const int gap_y = std::max(6, (parts.list.h - 2 * inset - 5 * h) / 4);
    const int column = index / 5, row = index % 5;
    return { parts.list.x + inset + column * (w + gap_x), parts.list.y + inset + row * (h + gap_y), w, h };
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
    for (int index = 0; index < int(targets.size()) && index < 10; ++index) {
        const Rect rect = farm_rect(index);
        const bool selected = status.farm_target == targets[std::size_t(index)];
        const bool hover = rect.contains(mouse_x, mouse_y) && status.enabled;
        box(canvas, rect, selected ? Colour{ 48, 40, 24 } : hover ? kHover : kCardFill, selected ? kGoldEdge : kBronzeDim);
        if (selected) accent(canvas, rect, kGoldEdge);
        const int text_x = rect.x + 16;
        const std::string_view name = d2d::autopilot::farm_name(targets[std::size_t(index)]);
        canvas.text(text_x, rect.mid_y(), name, Face::body, selected ? kGold : status.enabled ? kParchment : kMuted);
        const int name_w = canvas.measure(name, Face::body);
        const int tag_w = selected ? canvas.measure("Target", Face::small) + 14 : 0;
        const std::string_view where = farm_where(targets[std::size_t(index)]);
        canvas.text(rect.right() - 14 - tag_w, rect.mid_y(), fit(canvas, where, Face::small, rect.w - 30 - name_w - 16 - tag_w), Face::small, kMuted,
                    Align::right);
        if (selected) canvas.text(rect.right() - 14, rect.mid_y(), status.mode == Mode::farming ? "Target" : "Chosen", Face::small, kGold, Align::right);
    }
}

void press_farming(int x, int y, const Model& model, d2d::autopilot::Brain& brain) {
    if (!model.status.enabled) return;
    const FarmingParts parts = farming_parts();
    if (parts.leveling.contains(x, y)) brain.set_mode(Mode::leveling);
    if (parts.farming.contains(x, y)) brain.set_mode(Mode::farming);
    const auto targets = d2d::autopilot::farm_targets();
    for (int index = 0; index < int(targets.size()) && index < 10; ++index) {
        if (!farm_rect(index).contains(x, y)) continue;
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
    const int h = (content.h - 26 - 2 * gap) / 3;
    return { content.x, top + index * (h + gap), content.w, h };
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
                                 d2d::autopilot::kEndgameLevel);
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
    parts.roster = { content.x, content.y, content.w, content.h - 70 };
    parts.open = { content.right() - 220, content.bottom() - 46, 220, 42 };
    parts.note = { content.x, content.bottom() - 46, content.w - 240, 42 };
    return parts;
}

constexpr std::string_view kPartyClasses[] = { "Amazon", "Sorceress", "Necromancer", "Paladin", "Barbarian", "Druid", "Assassin" };

void draw_party(Canvas& canvas, const Model& model, int mouse_x, int mouse_y) {
    const PartyParts parts = party_parts();
    box(canvas, parts.roster, kStone, kBronzeDim);
    const int hx = parts.roster.x + 18;
    const int cols[] = { hx, hx + 170, hx + 310, hx + 400 };
    if (!model.party_available) {
        canvas.text(parts.roster.mid_x(), parts.roster.mid_y() - 22, "No offline party in this game", Face::body, kParchment, Align::centre);
        const auto lines = wrap(canvas, "The offline party lets up to seven AI heroes follow your character. It is offered in local "
                                        "softcore expansion games, from the Party button at the top left.", Face::small, parts.roster.w - 120);
        int y = parts.roster.mid_y() + 8;
        for (const auto& line : lines) { canvas.text(parts.roster.mid_x(), y, line, Face::small, kMuted, Align::centre); y += 17; }
    } else {
        const int head = parts.roster.y + 22;
        caption(canvas, cols[0], head, "HERO");
        caption(canvas, cols[1], head, "CLASS");
        caption(canvas, cols[2], head, "LEVEL");
        caption(canvas, cols[3], head, "BUILD");
        caption(canvas, parts.roster.right() - 18, head, "ROSTER");
        canvas.fill({ parts.roster.x + 12, head + 14, parts.roster.w - 24, 1 }, kBronzeDim);
        const int rows = std::max(1, int(model.party.size()));
        const int row_h = std::min(36, (parts.roster.bottom() - head - 24) / rows);
        for (int index = 0; index < int(model.party.size()); ++index) {
            const PartyRow& row = model.party[std::size_t(index)];
            const int top = head + 22 + index * row_h;
            const Rect line{ parts.roster.x + 10, top, parts.roster.w - 20, row_h - 4 };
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
    canvas.text(parts.note.x, parts.note.mid_y(), fit(canvas, note, Face::small, parts.note.w), Face::small, kMuted);
    button(canvas, parts.open, "Open Roster", "F8", ButtonStyle::normal, { parts.open.contains(mouse_x, mouse_y), model.party_available });
}

Action press_party(int x, int y, const Model& model) {
    if (model.party_available && party_parts().open.contains(x, y)) return Action::open_party;
    return Action::none;
}

// --- More tab: planned sections --------------------------------------------------------

void draw_more(Canvas& canvas, const Model&) {
    const Rect content = content_rect();
    caption(canvas, content.x, content.y + 6, "PLANNED FOR LATER");
    canvas.text(content.right(), content.y + 6, "Nothing here changes the bot yet", Face::small, kFaint, Align::right);
    struct Planned { std::string_view title, detail; };
    constexpr Planned planned[] = {
        { "Loot Rules", "What to pick up, keep, stash or sell." },
        { "Safety", "Life limits for town portals and emergency exits." },
        { "Custom Routes", "Your own order of areas and runs." },
        { "Skill Tuning", "Adjust the skill and stat plans." },
    };
    const int gap = 18;
    const int top = content.y + 26;
    const int w = (content.w - gap) / 2;
    const int h = (content.bottom() - top - gap) / 2;
    for (int index = 0; index < 4; ++index) {
        const Rect rect{ content.x + (index % 2) * (w + gap), top + (index / 2) * (h + gap), w, h };
        box(canvas, rect, kStone, kBronzeDim);
        canvas.text(rect.x + 22, rect.y + 34, planned[index].title, Face::body, kMuted);
        const std::string_view tag = "Planned";
        const int tag_w = canvas.measure(tag, Face::small) + 16;
        const Rect badge{ rect.right() - 20 - tag_w, rect.y + 25, tag_w, 18 };
        canvas.frame(badge, kBronzeDim);
        canvas.text(badge.mid_x(), badge.mid_y(), tag, Face::small, kFaint, Align::centre);
        int y = rect.y + 66;
        for (const auto& line : wrap(canvas, planned[index].detail, Face::small, rect.w - 44)) {
            canvas.text(rect.x + 22, y, line, Face::small, kFaint);
            y += 17;
        }
    }
}

}  // namespace

Rect compact_rect(const Model&) { return compact_parts(520).bar; }
Rect panel_rect() { return kPanel; }

Rect tab_rect(int index) {
    const int span = kPanel.w - 2 * kPad;
    const int w = (span - (kTabCount - 1) * kTabGap) / kTabCount;
    return { kPanel.x + kPad + index * (w + kTabGap), kTabTop, w, kTabH };
}

void Panel::draw(Canvas& canvas, const Model& model) const {
    if (!model.local_game && !model.status.enabled) return;
    if (!expanded_) {
        compact_w_ = compact_width(canvas, model);   // hit tests use the width as drawn
        draw_compact(canvas, model, mouse_x_, mouse_y_);
        return;
    }
    // Dim the world behind the panel a little so it reads as a window.
    canvas.fill(kPanel, kInk, 236);
    canvas.frame(kPanel, kBronze);
    canvas.frame({ kPanel.x + 3, kPanel.y + 3, kPanel.w - 6, kPanel.h - 6 }, kBronzeDim);
    draw_header(canvas, model, mouse_x_, mouse_y_);
    draw_tabs(canvas, tab_, mouse_x_, mouse_y_);
    switch (tab_) {
    case Tab::overview: draw_overview(canvas, model, mouse_x_, mouse_y_); break;
    case Tab::farming: draw_farming(canvas, model, mouse_x_, mouse_y_); break;
    case Tab::builds: draw_builds(canvas, model, mouse_x_, mouse_y_); break;
    case Tab::party: draw_party(canvas, model, mouse_x_, mouse_y_); break;
    case Tab::more: draw_more(canvas, model); break;
    }
    draw_footer(canvas);
}

bool Panel::covers(int x, int y, const Model& model) const {
    if (!model.local_game && !model.status.enabled) return false;
    if (expanded_) return kPanel.contains(x, y);
    return Rect{ kCompactX, kCompactY, compact_w_, kCompactH }.contains(x, y);
}

Action Panel::press(int x, int y, const Model& model, d2d::autopilot::Brain& brain, bool& taken) {
    taken = false;
    if (!model.local_game && !model.status.enabled) return Action::none;
    if (!expanded_) {
        const CompactParts parts = compact_parts(compact_w_);
        if (!covers(x, y, model)) return Action::none;
        taken = true;
        if (parts.panel.contains(x, y)) { expanded_ = true; return Action::none; }
        if (model.status.enabled && parts.pause.contains(x, y)) return Action::toggle_pause;
        expanded_ = true;   // anywhere else on the bar opens the panel
        return Action::none;
    }
    if (!kPanel.contains(x, y)) {   // a click outside closes the panel and goes no further
        expanded_ = false;
        taken = true;
        return Action::none;
    }
    taken = true;
    if (close_rect().contains(x, y)) { expanded_ = false; return Action::none; }
    if (header_toggle_rect().contains(x, y)) {
        if (!model.status.enabled) return model.local_game ? Action::toggle_enabled : Action::none;
        return Action::toggle_enabled;
    }
    for (int index = 0; index < kTabCount; ++index)
        if (tab_rect(index).contains(x, y)) { tab_ = kTabs[index].tab; return Action::none; }
    switch (tab_) {
    case Tab::overview: {
        const Action action = press_overview(x, y, model, taken);
        if (model.status.enabled && overview_parts().leveling.contains(x, y)) brain.set_mode(Mode::leveling);
        if (model.status.enabled && overview_parts().farming.contains(x, y)) brain.set_mode(Mode::farming);
        return action;
    }
    case Tab::farming: press_farming(x, y, model, brain); break;
    case Tab::builds: press_builds(x, y, brain); break;
    case Tab::party: return press_party(x, y, model);
    case Tab::more: break;
    }
    return Action::none;
}

}  // namespace d2d::client::autopilot_ui

namespace d2d::client {

std::string_view build_name(d2d::autopilot::Build build, int character_class) {
    constexpr std::string_view leveling[] = { "Jab", "Fire Bolt", "Teeth", "Holy Fire / Zeal", "Bash", "Firestorm", "Fire Blast" };
    constexpr std::string_view endgame[] = { "Charged Strike", "Frozen Orb", "Bone Spear", "Blessed Hammer", "Concentrate", "Tornado", "Lightning Sentry" };
    using d2d::autopilot::Build;
    if (build == Build::automatic) return "Auto";
    if (character_class < 0 || character_class >= int(std::size(leveling))) return "Unknown";
    return build == Build::leveling ? leveling[character_class] : endgame[character_class];
}

}  // namespace d2d::client
