// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: dcc font game
// test-sources: apps/d2d/common.cpp apps/d2d/items/cursor.cpp apps/d2d/items/items.cpp apps/d2d/panels/panels.cpp apps/d2d/panels/wide_bar.cpp apps/d2d/panels/stash_pages.cpp apps/d2d/panels/tall_panels.cpp apps/d2d/render/canvas.cpp apps/d2d/render/draw_list.cpp apps/d2d/ui.cpp
// test-includes: apps/d2d
// A click with the stash open: on the original page it is what it was; on a shared page the grid,
// the materials and the grail take and give through the shared stash's own commands, and nothing
// under them in the character's own stash is touched.

#include "items/cursor.hpp"
#include "panels/pad_prompt.hpp"
#include "panels/stash_pages.hpp"
#include "render/canvas.hpp"
#include "scene.hpp"

#include <d2s_items.hpp>
#include <dc6.hpp>
#include <grail.hpp>
#include <materials.hpp>
#include <protocol.hpp>
#include <rules.hpp>
#include <world.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

using namespace d2d::client;
using d2d::d2s::Item;
using d2d::game::StashPage;
using d2d::game::StashView;
namespace cmd = d2d::game::cmd;

// The client's own reads the picture from the MPQs.
const d2d::dc6::Sprite* d2d::client::Scene::item_sprite(const Item&) const { return nullptr; }
// The belt's button names in pad play; nothing is drawn here.
int d2d::client::prompt_width(const Scene&, std::string_view, int) { return 0; }
int d2d::client::prompt_height(int) { return 0; }
int d2d::client::fitting_size(const Scene&, std::string_view, int, int) { return 0; }
int d2d::client::draw_prompt(const Canvas&, const Scene&, int, int, std::string_view, const std::array<std::uint8_t, 3>&, const pad::HoldRing&, int) { return 0; }

namespace {

constexpr int kOwn = 7, kKept = 40, kCarried = 9;   // ids: in the personal stash, on the shared page, in the inventory

Item stored(const char* code, int item_id, int panel, int column, int row) {
    Item item;
    item.code = code;
    item.id = item_id;
    item.identified = true;
    item.location = d2d::d2s::item_location::kStored;
    item.panel = panel;
    item.column = column;
    item.row = row;
    return item;
}

struct Window {
    Scene scene;
    StashView view;
    d2d::rules::Grail grail;
    std::vector<Item> items;
    std::optional<Item> held;
    OpenPanels open{ .inv = true, .stash = true };

    explicit Window(StashPage page) {
        for (const char* code : { "axe", "gcv", "key" }) {
            auto& info = scene.rules.item_info[code];
            info.width = info.height = 1;
        }
        auto& bank = scene.stash_layout[1];
        bank.grid_x = 160; bank.grid_y = 143; bank.cols = 6; bank.rows = 8;
        auto& bag = scene.inv_layout[0];
        bag.grid_x = 419; bag.grid_y = 315; bag.cols = 10; bag.rows = 4;
        items = { stored("axe", kOwn, d2d::d2s::item_panel::kStash, 0, 0), stored("axe", kCarried, d2d::d2s::item_panel::kInventory, 0, 0) };
        view.available = true;
        view.page = page;
        view.tab_names = { "", "", "" };
        if (page == StashPage::kShared) { view.index = 1; view.items = { stored("axe", kKept, d2d::d2s::item_panel::kStash, 0, 0) }; }
        if (page == StashPage::kMaterials) view.materials = { { "gcv", 2u } };
        if (page == StashPage::kGrail) {
            auto& unique = view.items.emplace_back(stored("axe", kKept, d2d::d2s::item_panel::kStash, 0, 0));
            unique.quality = 7;
            unique.unique_id = 1;
        }
        grail.categories = { "Axes" };
        grail.first = { 0, 2 };
        for (const int row : { 0, 1 }) {
            grail.slots.push_back({ .kind = d2d::rules::GrailKind::kUnique, .row = row, .code = "axe", .category = 0 });
            grail.by_row[{ d2d::rules::GrailKind::kUnique, row }] = row;
        }
    }

    [[nodiscard]] CursorClick click(int x, int y) const {
        return stash_window_command(scene, { &view, nullptr, &grail }, 0, items, held, 0, open, x, y);
    }
    [[nodiscard]] CursorClick click(StashHit hit, int index = -1) const {
        for (const auto& box : stash_boxes(view, 0))
            if (box.click.hit == hit && box.click.index == index) return click(box.rect[0] + box.rect[2] / 2, box.rect[1] + box.rect[3] / 2);
        assert(false && "no such box");
        return {};
    }
};

constexpr int kGridX = 165, kGridY = 148, kBagX = 424, kBagY = 320;   // the first cell of each grid

template <class Wanted>
Wanted sent(const CursorClick& click) {
    assert(click.consumed && click.cmd);
    const auto* wanted = std::get_if<Wanted>(&*click.cmd);
    assert(wanted);
    return *wanted;
}

int material(std::string_view code) {
    const auto slots = d2d::rules::material_slots();
    for (std::size_t i = 0; i < slots.size(); ++i) if (slots[i].code == code) return int(i);
    return -1;
}

void test_personal() {
    Window window(StashPage::kPersonal);
    assert(sent<cmd::ToCursor>(window.click(kGridX, kGridY)).item == kOwn);
    assert(sent<cmd::ToCursor>(window.click(kBagX, kBagY)).item == kCarried);
    window.open.ctrl = true;                                   // no store: the click is taken, nothing moves
    assert(window.click(kBagX, kBagY).consumed && !window.click(kBagX, kBagY).cmd);
    window.held = stored("axe", 3, 0, 0, 0);
    const auto onto = sent<cmd::ToGrid>(window.click(kGridX + 29, kGridY));
    assert(onto.panel == d2d::d2s::item_panel::kStash && onto.col == 1 && onto.row == 0);
}

void test_unavailable() {
    Window window(StashPage::kShared);
    window.view.available = false;
    assert(sent<cmd::ToCursor>(window.click(kGridX, kGridY)).item == kOwn);
    assert(!window.click(100, 45).consumed);                   // no strip
}

void test_shared_tab() {
    Window window(StashPage::kShared);
    const auto taken = sent<cmd::StashTake>(window.click(kGridX, kGridY));
    assert(taken.page == StashPage::kShared && taken.item == kKept && !taken.to_bag);
    window.open.ctrl = true;
    assert(sent<cmd::StashTake>(window.click(kGridX, kGridY)).to_bag);
    window.open.ctrl = false;
    const auto empty = window.click(kGridX + 58, kGridY);
    assert(empty.consumed && !empty.cmd);

    window.held = stored("axe", 3, 0, 0, 0);
    const auto onto = sent<cmd::StashPut>(window.click(kGridX + 29, kGridY + 29));
    assert(onto.page == StashPage::kShared && onto.index == 1 && onto.col == 1 && onto.row == 1);
}

void test_stacks() {
    Window window(StashPage::kShared);
    window.scene.rules.item_base["key"].max_stack = 12;
    window.scene.rules.item_base["key"].stackable = true;
    window.view.items = { stored("key", kKept, d2d::d2s::item_panel::kStash, 0, 0) };
    window.view.items[0].quantity = 3;
    window.held = stored("key", 3, 0, 0, 0);
    window.held->quantity = 2;
    assert(sent<cmd::StashStack>(window.click(kGridX, kGridY)).item == kKept);
}

void test_materials() {
    Window window(StashPage::kMaterials);
    const auto taken = sent<cmd::StashTake>(window.click(StashHit::kMaterialCell, material("gcv")));
    assert(taken.page == StashPage::kMaterials && taken.code == "gcv" && !taken.to_bag);
    const auto none = window.click(StashHit::kMaterialCell, material("gfv"));
    assert(none.consumed && !none.cmd);
    window.held = stored("gcv", 3, 0, 0, 0);                   // anywhere on the page
    assert(sent<cmd::StashPut>(window.click(StashHit::kMaterialCell, material("skz"))).page == StashPage::kMaterials);
    assert(sent<cmd::StashPut>(window.click(100, 100)).page == StashPage::kMaterials);
}

void test_grail() {
    Window window(StashPage::kGrail);
    const auto taken = sent<cmd::StashTake>(window.click(StashHit::kGrailCell, 1));
    assert(taken.page == StashPage::kGrail && taken.item == kKept);
    assert(window.click(StashHit::kGrailCell, 0).consumed && !window.click(StashHit::kGrailCell, 0).cmd);
    window.held = stored("axe", 3, 0, 0, 0);
    assert(sent<cmd::StashPut>(window.click(StashHit::kGrailCell, 0)).page == StashPage::kGrail);
}

void test_send() {
    for (const auto page : { StashPage::kShared, StashPage::kMaterials, StashPage::kGrail }) {
        Window window(page);
        window.open.ctrl = true;
        const auto moved = sent<cmd::StashSend>(window.click(kBagX, kBagY));
        assert(moved.page == page && moved.item == kCarried && moved.index == window.view.index);
        window.open.ctrl = false;
        assert(sent<cmd::ToCursor>(window.click(kBagX, kBagY)).item == kCarried);
        // The stash shut, a store open: Ctrl sells, or is refused, as ever.
        window.open = { .inv = true, .ctrl = true, .store = true };
        const auto sale = window.click(kBagX, kBagY);
        assert(sale.consumed && (sale.refused || (sale.cmd && std::holds_alternative<cmd::Sell>(*sale.cmd))));
    }
}

void test_strip() {
    Window window(StashPage::kGrail);
    assert(sent<cmd::StashShow>(window.click(StashHit::kPersonal)).page == StashPage::kPersonal);
    assert(sent<cmd::StashShow>(window.click(StashHit::kMaterials)).page == StashPage::kMaterials);
    const auto shown = sent<cmd::StashShow>(window.click(StashHit::kTab, 2));
    assert(shown.page == StashPage::kShared && shown.index == 2);
    static_cast<void>(sent<cmd::StashAddTab>(window.click(StashHit::kAdd)));
    assert(window.click(StashHit::kRight).consumed && !window.click(StashHit::kRight).cmd);   // the strip's own (stash_tabs.cpp)
    // The hand full still turns the page: an item goes from one to another.
    window.held = stored("axe", 3, 0, 0, 0);
    assert(sent<cmd::StashShow>(window.click(StashHit::kMaterials)).page == StashPage::kMaterials);
}

// 20 uniques and 3 sets: two pages, then one; the arrows go round.
void test_grail_pages() {
    Window window(StashPage::kGrail);
    window.grail.categories = { "Axes", "Sets" };
    window.grail.first = { 0, 20, 23 };
    const auto turned = [&](int from, StashHit hit) {
        window.view.index = from;
        const auto shown = sent<cmd::StashShow>(window.click(hit));
        assert(shown.page == StashPage::kGrail);
        return shown.index;
    };
    assert(turned(0, StashHit::kPageNext) == 1 && turned(1, StashHit::kPageNext) == 0 && turned(0, StashHit::kPageBack) == 1);
    assert(turned(1, StashHit::kCategoryNext) == 100 && turned(100, StashHit::kCategoryNext) == 0 && turned(0, StashHit::kCategoryBack) == 100);
    assert(turned(100, StashHit::kPageNext) == 100);
}

// The Cube over the stash: only its grid.
void test_cube_open() {
    Window window(StashPage::kShared);
    window.open.cube = true;
    const auto under = window.click(kGridX, kGridY);
    assert(!under.cmd);
}

}  // namespace

int main() try {
    test_personal();
    test_unavailable();
    test_shared_tab();
    test_stacks();
    test_materials();
    test_grail();
    test_send();
    test_strip();
    test_grail_pages();
    test_cube_open();
    std::printf("stash clicks: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
