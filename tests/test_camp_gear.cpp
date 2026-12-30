// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: rules
// test-includes: apps/d2d components/game
#include "autopilot/camp_gear.hpp"

#include <gear_marks.hpp>
#include <item_gen.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <exception>
#include <sstream>

namespace camp = d2d::client::camp;
namespace body = d2d::d2s::body_location;
namespace place = d2d::d2s::item_location;
namespace panel = d2d::d2s::item_panel;
using camp::Item;

namespace {
Item piece(const char* code, int id, int slot = 0) {
    Item item;
    item.code = code;
    item.id = id;
    item.uid = std::uint32_t(id + 100);
    item.identified = true;
    item.slot = slot;
    item.location = slot ? place::kEquipped : place::kStored;
    item.panel = slot ? 0 : panel::kInventory;
    return item;
}
}

int main() try {
    d2d::rules::Tables tables;
    for (const auto code : { "rin", "cap", "swd", "two", "shd" }) {
        tables.item_info[code].type = code;
        tables.item_base[code] = {};
    }
    tables.types["rin"].body = { body::kRightRing, body::kLeftRing };
    tables.types["cap"].body = { body::kHead, 0 };
    tables.types["swd"].body = { body::kRightArm, body::kLeftArm };
    tables.types["two"].body = { body::kRightArm, body::kLeftArm };
    tables.types["shd"].body = { body::kLeftArm, 0 };
    tables.item_info["two"].two_handed = true;
    tables.item_info["two"].kind = 2;
    tables.item_info["shd"].kind = 1;
    const d2d::rules::Wearer hero{ 0, 40, 40, 20 };
    int kept = -1;
    const auto ring = piece("rin", 1);
    const std::vector<Item> original{ piece("rin", 2, body::kLeftRing), ring };
    auto trial = original;
    auto why = camp::try_fit(tables, ring, false, trial, body::kLeftRing, hero, 1, 1, 1, kept);
    assert(why.empty() && trial.size() == 2);
    const auto worn = std::ranges::find(trial, 1, &Item::id);
    const auto old = std::ranges::find(trial, 2, &Item::id);
    assert(worn != trial.end() && worn->camp_locked && camp::worn_slot(*worn) == body::kLeftRing);
    assert(old != trial.end() && old->location == place::kStored && old->panel == panel::kInventory);
    assert(!d2d::rules::sellable(tables, *worn));
    assert(original[0].slot == body::kLeftRing && original[1].location == place::kStored);
    std::optional<Item> hand = piece("rin", 3);
    const bool swapped = d2d::rules::equip(tables, trial, hand, body::kLeftRing, hero, 1, 10, 4);
    assert(!swapped && hand && hand->id == 3);
    auto cap = piece("cap", 4);
    trial = { piece("cap", 5, body::kHead), cap };
    trial.front().camp_locked = true;
    hand.reset();
    const bool replaced = d2d::rules::equip_from_bag(tables, trial, hand, cap.id, hero, 1, 10, 4);
    assert(!replaced && trial.front().id == 5 && trial.front().camp_locked);
    why = camp::try_fit(tables, cap, false, trial, body::kHead, hero, 1, 10, 4, kept);
    assert(!why.empty());
    trial = { piece("shd", 7, body::kLeftArm) };
    trial.front().camp_locked = true;
    const auto sword = piece("two", 8);
    why = camp::try_fit(tables, sword, true, trial, body::kRightArm, hero, 1, 10, 4, kept);
    assert(!why.empty() && trial.size() == 1 && trial.front().camp_locked);
    trial = { piece("cap", 6, body::kHead), ring };
    why = camp::try_fit(tables, cap, true, trial, body::kHead, hero, 1, 1, 1, kept);
    assert(!why.empty());  // Donor's vacated space is not available to the follower.
    trial.clear();
    why = camp::try_fit(tables, cap, true, trial, body::kHead, hero, 21, 10, 4, kept);
    assert(!why.empty() && trial.empty());
    why = camp::try_fit(tables, cap, true, trial, body::kHead, hero, 20, 10, 4, kept);
    assert(why.empty() && trial.size() == 1 && trial.front().camp_locked && trial.front().uid == cap.uid);
    assert(!camp::kept_others(original, trial, body::kHead));
    cap.panel = panel::kStash;
    assert(!camp::candidate(tables, cap, body::kHead));
    cap.panel = panel::kInventory;
    tables.item_base["cap"].quest = true;
    assert(!camp::candidate(tables, cap, body::kHead));
    tables.item_base["cap"].quest = false;
    tables.item_base["cap"].stackable = true;
    assert(!camp::candidate(tables, cap, body::kHead));
    tables.item_base["cap"].stackable = false;
    cap.uid = 0;
    assert(!camp::candidate(tables, cap, body::kHead));

    d2d::game::GearMarks marks;
    marks.read_mark("0000abcd");
    marks.lock(123, true);
    marks.lock(0, true);
    std::istringstream input(marks.marks());
    d2d::game::GearMarks loaded;
    for (std::string line; std::getline(input, line);) loaded.read_mark(line);
    assert(loaded.gear.contains(0xabcd) && loaded.gear.contains(123));
    assert(loaded.locked.size() == 1 && loaded.locked.contains(123));
    loaded.lock(123, false);
    assert(loaded.locked.empty() && loaded.gear.contains(123));
    for (int width : { 640, 800 }) {
        const camp::Layout layout(width, width == 640 ? 480 : 600);
        for (int index = 0; index < 4; ++index) {
            const auto button = camp::Fitting::control(layout, index);
            assert(layout.frame().contains(button.x + button.width - 1, button.y + button.height - 1));
            assert(!layout.switch_view().contains(button.x, button.y));
            for (int row = 0; row < camp::Fitting::kRows; ++row) {
                const auto rect = camp::Fitting::option(layout, row);
                assert(rect.y + rect.height <= button.y && layout.frame().contains(rect.x + rect.width - 1, rect.y));
            }
        }
    }
    std::puts("test_camp_gear: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
