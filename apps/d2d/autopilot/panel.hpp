// SPDX-License-Identifier: GPL-3.0-or-later
// The autopilot panel: a compact status bar in the top-left corner and, opened
// from it, a tabbed control panel. Layout, drawing and clicks live here and
// talk to the screen only through Canvas, so the session (hud.cpp) and a
// preview or test can draw the same panel. docs/autopilot.md "Panel".
#pragma once


#include <autopilot.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace d2d::client::autopilot_ui {

struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    [[nodiscard]] constexpr bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    [[nodiscard]] constexpr int right() const { return x + w; }
    [[nodiscard]] constexpr int bottom() const { return y + h; }
    [[nodiscard]] constexpr int mid_x() const { return x + w / 2; }
    [[nodiscard]] constexpr int mid_y() const { return y + h / 2; }
};

struct Colour { std::uint8_t r = 0, g = 0, b = 0; };

enum class Face { small, body, title };   // font6, font16, the Exocet title face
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
};

// Everything the panel shows, gathered by the session each frame.
struct Model {
    d2d::autopilot::Status status;
    int character_class = 3;
    std::string area;                  // the level the hero is in
    bool local_game = true;            // false in a joined or hosted network game: no bot there
    bool party_available = false;      // the offline party roster can open
    bool party_active = false;         // a hero has joined
    std::vector<PartyRow> party;
};

enum class Tab { overview, farming, builds, party, more };

// What a click asks the session to do.
enum class Action { none, toggle_enabled, toggle_pause, open_party };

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
    void collapse() { expanded_ = false; }
    [[nodiscard]] Tab tab() const { return tab_; }
    void show(Tab tab) { tab_ = tab; expanded_ = true; }

private:
    bool expanded_ = false;
    Tab tab_ = Tab::overview;
    int mouse_x_ = -1, mouse_y_ = -1;
    mutable int compact_w_ = 520;          // the compact bar's width as last drawn
};

// The compact bar and the expanded panel, for tests and for placing neighbours.
[[nodiscard]] Rect compact_rect(const Model& model);
[[nodiscard]] Rect panel_rect();
[[nodiscard]] Rect tab_rect(int index);

}  // namespace d2d::client::autopilot_ui
