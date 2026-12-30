// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "autopilot/journey.hpp"
#include "autopilot/party_meter.hpp"

#include <d2s_items.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace d2d::client::camp {

struct Box {
    int x, y, width, height;
    [[nodiscard]] bool contains(int left, int top) const {
        return left >= x && left < x + width && top >= y && top < y + height;
    }
};

// Mouse coordinates are already in the centre UI viewport, including on widescreen.
struct Layout {
    int left, top;
    Layout(int width, int height) : left((width - 608) / 2), top((height - 432) / 2) {}
    [[nodiscard]] Box frame() const { return { left, top, 608, 432 }; }
    [[nodiscard]] Box roster() const { return { left + 408, top + 8, 90, 26 }; }
    [[nodiscard]] Box close() const { return { left + 505, top + 8, 92, 26 }; }
    [[nodiscard]] Box switch_view() const { return { left + 14, top + 377, 214, 35 }; }
    [[nodiscard]] Box newer() const { return { left + 246, top + 388, 90, 28 }; }
    [[nodiscard]] Box older() const { return { left + 506, top + 388, 90, 28 }; }
    [[nodiscard]] Box portrait(int index) const { return { left + 11 + 84 * index, top + 42, 82, 120 }; }
    [[nodiscard]] Box gear(int slot) const { return { left + 246, top + 190 + 19 * (slot - 1), 350, 18 }; }
    [[nodiscard]] int pick(int x, int y) const {
        for (int index = 0; index < 7; ++index)
            if (portrait(index).contains(x, y)) return index;
        return -1;
    }
};

inline constexpr Box kCampButton{ 445, 67, 145, 34 };
inline constexpr std::array<std::string_view, 12> kPlaces{
    "Head", "Neck", "Armor", "Right hand", "Left hand", "Right ring", "Left ring",
    "Belt", "Boots", "Gloves", "Swap R", "Swap L"
};

// Index by oldest-first position so subsequent appends do not change the selection.
struct History {
    static constexpr std::size_t kRows = 5;
    std::vector<std::size_t> positions;
    std::size_t page = 0;
    bool shown = false;

    void select(const Journey& journal, std::string_view name, int difficulty) {
        positions.clear();
        page = 0;
        const auto count = journal.count(Chapter::moments);
        for (std::size_t row = 0; row < count; ++row) {
            const auto& event = journal.entry(Chapter::moments, row);
            if (event.chapter == Chapter::moments && event.area == name && event.difficulty == difficulty)
                positions.push_back(count - 1 - row);
        }
    }

    [[nodiscard]] std::size_t pages() const { return positions.empty() ? 1 : 1 + (positions.size() - 1) / kRows; }

    void click(const Layout& layout, int x, int y) {
        if (layout.switch_view().contains(x, y)) shown = !shown;
        else if (shown && layout.newer().contains(x, y) && page) --page;
        else if (shown && layout.older().contains(x, y) && page + 1 < pages()) ++page;
    }

    [[nodiscard]] const JourneyEntry* entry(const Journey& journal, std::size_t row) const {
        const auto index = page * kRows + row;
        const auto count = journal.count(Chapter::moments);
        if (row >= kRows || index >= positions.size() || positions[index] >= count) return nullptr;
        return &journal.entry(Chapter::moments, count - 1 - positions[index]);
    }
};

// The renderer numbers other players from -4000 down. Validate the slot as
// well as the rendered id so a stale or unrelated character cannot open Camp.
template<class Others, class Slots>
int target(int hovered, const Others& others, const Slots& slots) {
    if (hovered > -4000) return -1;
    const auto index = std::size_t(-4000 - hovered);
    if (index >= others.size()) return -1;
    const auto& other = others[index];
    for (std::size_t pos = 0; pos < slots.size(); ++pos) {
        const auto& slot = slots[pos];
        if (slot.player >= 0 && std::uint32_t(slot.player) == other.id && slot.name == other.name) return int(pos);
    }
    return -1;
}

inline int worn_slot(const d2d::d2s::Item& item) {
    if (item.location != d2d::d2s::item_location::kEquipped || item.slot < 1 || item.slot > int(kPlaces.size())) return 0;
    return item.slot;
}

inline std::string_view distinction(const autopilot_ui::PartyCareer& record) {
    if (!record.games) return "New recruit";
    if (record.streak >= 2) return "Reigning champion";
    if (record.support_wins > 0 && record.support_wins >= record.damage_wins &&
        record.support_wins >= record.kill_wins && record.support_wins >= record.burst_wins) return "Lifeline";
    if (record.kill_wins > record.damage_wins && record.kill_wins >= record.burst_wins) return "Slayer";
    if (record.burst_wins > record.damage_wins) return "Heavy hitter";
    return record.damage_wins ? "Vanguard" : "Adventurer";
}

}  // namespace d2d::client::camp
