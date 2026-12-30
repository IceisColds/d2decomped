// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: d2s
// test-includes: apps/d2d components/game
// test-sources: apps/d2d/autopilot/journey.cpp
#include "autopilot/camp.hpp"

#include <cassert>
#include <cstdio>
#include <exception>
#include <string>
#include <vector>

using namespace d2d::client;

int main() try {
    for (const int width : { 640, 800, 1400 }) {
        const int height = width == 640 ? 480 : 600;
        const camp::Layout layout(width, height);
        const auto frame = layout.frame();
        assert(frame.x >= 0 && frame.y >= 0 && frame.x + frame.width <= width && frame.y + frame.height <= height);
        for (const bool history : { false, true }) {
            std::vector<camp::Box> buttons{ layout.close(), layout.roster(), layout.switch_view() };
            for (int index = 0; index < 7; ++index) {
                const auto rect = layout.portrait(index);
                buttons.push_back(rect);
                assert(layout.pick(rect.x, rect.y) == index);
                assert(layout.pick(rect.x + rect.width - 1, rect.y + rect.height - 1) == index);
                assert(layout.pick(rect.x + rect.width, rect.y) == -1);
            }
            if (history) {
                buttons.push_back(layout.older());
                buttons.push_back(layout.newer());
            } else {
                for (int slot = 1; slot <= 12; ++slot) buttons.push_back(layout.gear(slot));
            }
            for (const auto& rect : buttons) {
                assert(frame.contains(rect.x, rect.y));
                assert(frame.contains(rect.x + rect.width - 1, rect.y + rect.height - 1));
                for (const auto& other : buttons)
                    assert(&other == &rect || other.x >= rect.x + rect.width || rect.x >= other.x + other.width ||
                           other.y >= rect.y + rect.height || rect.y >= other.y + other.height);
            }
        }
    }
    struct Other { std::uint32_t id; std::string name; };
    struct Slot { int player; const char* name; };
    const std::vector<Other> others{ { 11, "Nox" }, { 12, "Galen" }, { 15, "Kira" } };
    const std::vector<Slot> slots{ { 12, "Galen" }, { -1, "Kira" }, { 11, "Nox" }, { 15, "Rowan" } };
    assert(camp::target(-4000, others, slots) == 2);
    assert(camp::target(-4001, others, slots) == 0);
    assert(camp::target(-4002, others, slots) == -1);
    assert(camp::target(-4003, others, slots) == -1);
    assert(camp::target(-3000, others, slots) == -1);
    d2d::d2s::Item item;
    for (int slot = 0; slot <= 13; ++slot) {
        item.slot = slot;
        item.location = d2d::d2s::item_location::kEquipped;
        assert(camp::worn_slot(item) == ((slot >= 1 && slot <= 12) ? slot : 0));
        item.location = 0;
        assert(!camp::worn_slot(item));
    }
    autopilot_ui::PartyCareer record;
    assert(camp::distinction(record) == "New recruit");
    record.games = 7;
    record.support_wins = 3;
    assert(camp::distinction(record) == "Lifeline");
    record.streak = 2;
    assert(camp::distinction(record) == "Reigning champion");

    Journey journal;
    const CareerHero hero{ "Lyra", 1, true, false };
    journal.open({}, hero, 1, 78);
    journal.note(Chapter::moments, "Nox", "Nightmare");
    journal.open({}, hero, 2, 79);
    for (int index = 0; index < 6; ++index)
        journal.note(Chapter::moments, "Nox", "PB " + std::to_string(index));
    journal.note(Chapter::moments, "Vex", "Other hero");
    journal.note(Chapter::finds, "Nox", "Other chapter");
    camp::History history;
    const camp::Layout layout(640, 480);
    history.select(journal, "Nox", 2);
    assert(history.pages() == 2 && history.entry(journal, 0)->title == "PB 5");
    journal.note(Chapter::moments, "Vex", "Later");
    history.click(layout, layout.older().x, layout.older().y);
    assert(!history.shown && !history.page);
    history.click(layout, layout.switch_view().x, layout.switch_view().y);
    for (int i = 0; i < 2; ++i) history.click(layout, layout.older().x, layout.older().y);
    assert(history.shown && history.page == 1 && history.entry(journal, 0)->title == "PB 0");
    assert(!history.entry(journal, 1));
    history.click(layout, layout.newer().x, layout.newer().y);
    assert(history.entry(journal, 0)->title == "PB 5");
    history.select(journal, "Vex", 2);
    assert(history.entry(journal, 0)->title == "Later" && history.page == 0);
    history.select(journal, "Kira", 2);
    assert(history.pages() == 1 && !history.entry(journal, 0));
    std::puts("test_party_camp: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
