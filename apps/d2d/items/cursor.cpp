// SPDX-License-Identifier: GPL-3.0-or-later
// Definitions for items/cursor.hpp: the item in hand and panel clicks.
#include "items/cursor.hpp"

#include "common.hpp"
#include "items/ctrl_click.hpp"
#include "panels/panels.hpp"
#include "panels/shared_stash.hpp"
#include "scene.hpp"

#include <d2s_items.hpp>
#include <grail.hpp>
#include <item_gen.hpp>
#include <materials.hpp>
#include <rules.hpp>
#include <wear.hpp>
#include <world.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace d2d::client {

namespace {

using d2d::game::StashPage;

// The held item is drawn centred on the cursor: its top-left cell is the
// one under the cursor, shifted back half its size. {column, row}
std::pair<int, int> held_cell(const d2d::rules::Tables& tables, const Scene::InvLayout& layout, const d2d::d2s::Item& held, int mouse_x, int mouse_y) {
    const auto [width, height] = d2d::rules::item_size(tables, held.code);
    return { int(std::floor((float(mouse_x - layout.grid_x) - float((width - 1) * layout.box_w) / 2.f) / float(layout.box_w))),
             int(std::floor((float(mouse_y - layout.grid_y) - float((height - 1) * layout.box_h) / 2.f) / float(layout.box_h))) };
}

bool over_grid(const Scene::InvLayout& layout, int mouse_x, int mouse_y) {
    return mouse_x >= layout.grid_x && mouse_x < layout.grid_x + layout.cols * layout.box_w
        && mouse_y >= layout.grid_y && mouse_y < layout.grid_y + layout.rows * layout.box_h;
}

// The category or page `step` on, round the end.
cmd::StashShow turned(const d2d::rules::Grail& grail, int index, StashHit hit) {
    const auto round = [](int value, int step, int count) { return count > 0 ? (value + step + count) % count : 0; };
    const int category = index / d2d::game::kGrailCategory, page = index % d2d::game::kGrailCategory;
    const int step = hit == StashHit::kCategoryNext || hit == StashHit::kPageNext ? 1 : -1;
    const bool by_page = hit == StashHit::kPageNext || hit == StashHit::kPageBack;
    return { .page = StashPage::kGrail,
             .index = by_page ? category * d2d::game::kGrailCategory + round(page, step, grail.pages(category))
                              : round(category, step, int(grail.categories.size())) * d2d::game::kGrailCategory };
}

// The click on a shared tab's grid.
CursorClick shared_grid_command(const Scene& scene, const d2d::game::StashView& view, const std::optional<d2d::d2s::Item>& held,
                                const OpenPanels& open, int mouse_x, int mouse_y) {
    const auto& layout = scene.stash_layout[open.expansion ? 1 : 0];
    if (held) {
        const auto [col, row] = held_cell(scene.rules, layout, *held, mouse_x, mouse_y);
        const auto drop = d2d::rules::held_on_grid(scene.rules, view.items, *held, d2d::d2s::item_panel::kStash, layout.cols, layout.rows, col, row, 0, 0);
        if (drop.kind == d2d::rules::HeldDrop::kPlace) return { true, cmd::StashPut{ .page = StashPage::kShared, .index = view.index, .col = col, .row = row } };
        if (drop.kind == d2d::rules::HeldDrop::kStack) return { true, cmd::StashStack{ drop.target } };
        return { true, {} };                                 // ponytail: no socketing or filling a tome inside a shared tab
    }
    for (const auto& item : view.items) {
        const auto rect = grid_rect(scene, layout, item);
        if (mouse_x >= rect[0] && mouse_x < rect[0] + rect[2] && mouse_y >= rect[1] && mouse_y < rect[1] + rect[3])
            return { true, cmd::StashTake{ .page = StashPage::kShared, .item = item.id, .code = {}, .to_bag = open.ctrl } };
    }
    return { true, {} };
}

// The hand empty, a cell of the materials or the grail: what's kept there, if anything is.
CursorClick cell_command(const SharedStashShown& stash, const StashClick& hit, bool to_bag) {
    const auto& view = *stash.view;
    if (hit.hit == StashHit::kMaterialCell) {
        const std::string code{ d2d::rules::material_slots()[std::size_t(hit.index)].code };
        if (std::ranges::contains(view.materials, code, &std::pair<std::string, std::uint32_t>::first))
            return { true, cmd::StashTake{ .page = StashPage::kMaterials, .item = -1, .code = code, .to_bag = to_bag } };
    }
    if (hit.hit == StashHit::kGrailCell && stash.grail) {
        const auto [first, last] = stash.grail->page_slots(view.index / d2d::game::kGrailCategory, view.index % d2d::game::kGrailCategory);
        const int slot = first + hit.index;
        const auto kept = std::ranges::find_if(view.items, [&](const d2d::d2s::Item& item) { return d2d::rules::grail_slot(*stash.grail, item) == slot; });
        if (slot < last && kept != view.items.end()) return { true, cmd::StashTake{ .page = StashPage::kGrail, .item = kept->id, .code = {}, .to_bag = to_bag } };
    }
    return { true, {} };
}

}  // namespace

CursorClick item_cursor_command(const Scene& scene, const std::vector<d2d::d2s::Item>& items, const std::optional<d2d::d2s::Item>& held,
                                int save_cls, const OpenPanels& open, int mouse_x, int mouse_y) {
    const auto& tables = scene.rules;
    auto inside = [&](int x, int y, int width, int height) { return mouse_x >= x && mouse_x < x + width && mouse_y >= y && mouse_y < y + height; };
    // Grids: the inventory (panel 1), and the stash (5) or cube (4) on the left.
    struct Grid { const Scene::InvLayout* layout; int panel; };
    std::vector<Grid> grids;
    const auto& inv = scene.inv_layout[std::size_t(save_cls)];
    if (open.inv) grids.push_back({ &inv, d2d::d2s::item_panel::kInventory });
    if (open.cube) grids.push_back({ &scene.cube_layout, d2d::d2s::item_panel::kCube });
    else if (open.stash) grids.push_back({ &scene.stash_layout[open.expansion ? 1 : 0], d2d::d2s::item_panel::kStash });
    for (const auto& [layout, panel] : grids) {
        if (!over_grid(*layout, mouse_x, mouse_y)) continue;
        if (held) {
            const auto [col, row] = held_cell(tables, *layout, *held, mouse_x, mouse_y);
            using Drop = d2d::rules::HeldDrop;
            const auto drop = d2d::rules::held_on_grid(tables, items, *held, panel, layout->cols, layout->rows, col, row, scene.cube_layout.cols, scene.cube_layout.rows);
            switch (drop.kind) {
                case Drop::kPlace: return { true, cmd::ToGrid{ panel, col, row } };
                case Drop::kStack: return { true, cmd::Stack{ drop.target } };
                case Drop::kSocket: return { true, cmd::Socket{ drop.target } };
                case Drop::kTome: return { true, cmd::ScrollToBook{ drop.target } };
                case Drop::kCube: return { true, cmd::ToCube{ drop.target } };
                case Drop::kCubeFull: return { .consumed = true, .refused = true };   // FUN_004cb9c0, 0x13: "impossible"
                case Drop::kNone: return { true, {} };
            }
            return { true, {} };
        }
        for (const auto& item : items) {
            if (item.location != d2d::d2s::item_location::kStored || item.panel != panel) continue;
            const auto rect = grid_rect(scene, *layout, item);
            if (!inside(rect[0], rect[1], rect[2], rect[3])) continue;
            // Ctrl, before Shift: sold with a store open, else nothing (ctrl_click.hpp).
            if (open.ctrl)
                switch (ctrl_click::outcome(open.store, d2d::rules::sellable(tables, item))) {
                    case ctrl_click::Outcome::sell: return { true, cmd::Sell{ item.id } };
                    case ctrl_click::Outcome::refused: return { .consumed = true, .refused = true };
                    case ctrl_click::Outcome::none: return { true, {} };
                }
            // Shift: a Beltable inventory item to the belt, the host picks
            // the box; nothing goes into the hand (FUN_0048ffe0, 0x49029d).
            if (open.shift && panel == d2d::d2s::item_panel::kInventory && d2d::rules::beltable(tables, item)) return { true, cmd::AutoBelt{ item.id } };
            return { true, cmd::ToCursor{ item.id } };
        }
        return { true, {} };
    }
    if (open.inv)
        for (int slot = d2d::d2s::body_location::kFirst; slot <= d2d::d2s::body_location::kLast; ++slot) {
            const auto& rect = inv.slots[std::size_t(slot)];
            if (rect[2] <= 0 || !inside(rect[0], rect[1], rect[2], rect[3])) continue;
            if (held)
                for (const auto& item : items)
                    if (item.location == d2d::d2s::item_location::kEquipped && item.slot == slot && d2d::rules::takes_socket(tables, *held, item)) return { true, cmd::Socket{ item.id } };
            if (held) return { true, cmd::ToBody{ slot } };
            for (const auto& item : items)
                if (item.location == d2d::d2s::item_location::kEquipped && item.slot == slot) return { true, cmd::ToCursor{ item.id } };
            if (const int two_hander = d2d::rules::two_hander_beside(tables, items, slot); two_hander >= 0) return { true, cmd::ToCursor{ two_hander } };
            return { true, {} };
        }
    // The I / II tabs: 0x18 px over either hand's box, the cursor empty, an
    // expansion game: the swap (FUN_00486860 -> FUN_0048a730, as W).
    if (open.inv && open.expansion && !held)
        for (const int slot : { d2d::d2s::body_location::kRightArm, d2d::d2s::body_location::kLeftArm }) {
            const auto& rect = inv.slots[std::size_t(slot)];
            if (rect[2] > 0 && mouse_x >= rect[0] && mouse_x <= rect[0] + rect[2] && mouse_y >= rect[1] - 0x18 && mouse_y < rect[1]) return { true, cmd::SwapWeapons{} };
        }
    // Belt boxes: row 1 on the HUD strip, the rest with the popup open.
    const auto& belt = scene.belts[std::size_t(belt_index(scene, items))];
    for (int box = 0; box < belt.boxes && box < int(belt.box.size()); ++box) {
        if (box > 3 && !open.belt_popup) break;
        const auto& rect = belt.box[std::size_t(box)];
        if (rect[1] <= rect[0] || mouse_x < rect[0] || mouse_x > rect[1] || mouse_y < rect[2] || mouse_y > rect[3]) continue;
        if (held) return { true, cmd::ToBelt{ box } };
        for (const auto& item : items)
            if (item.location == d2d::d2s::item_location::kBelt && item.column == box) return { true, cmd::ToCursor{ item.id } };
        return {};                                         // empty box: the strip toggles the popup
    }
    return {};
}

CursorClick stash_window_command(const Scene& scene, const SharedStashShown& stash, int first_tab, const std::vector<d2d::d2s::Item>& items,
                                 const std::optional<d2d::d2s::Item>& held, int save_cls, const OpenPanels& open, int mouse_x, int mouse_y) {
    if (!open.stash || open.cube || !stash.view || !stash.view->available) return item_cursor_command(scene, items, held, save_cls, open, mouse_x, mouse_y);
    const auto& view = *stash.view;
    const auto hit = stash_hit(view, first_tab, mouse_x, mouse_y);
    const auto show = [](StashPage page, int index) { return CursorClick{ true, cmd::StashShow{ .page = page, .index = index } }; };
    switch (hit.hit) {
        case StashHit::kPersonal: return show(StashPage::kPersonal, 0);
        case StashHit::kTab: return show(StashPage::kShared, hit.index);
        case StashHit::kMaterials: return show(StashPage::kMaterials, 0);
        case StashHit::kGrail: return show(StashPage::kGrail, 0);
        case StashHit::kAdd: return { true, cmd::StashAddTab{} };
        case StashHit::kLeft:
        case StashHit::kRight: return { true, {} };
        case StashHit::kCategoryBack:
        case StashHit::kCategoryNext:
        case StashHit::kPageBack:
        case StashHit::kPageNext: return stash.grail ? CursorClick{ true, turned(*stash.grail, view.index, hit.hit) } : CursorClick{ true, {} };
        case StashHit::kMaterialCell:
        case StashHit::kGrailCell:
        case StashHit::kNone: break;
    }
    if (view.page == StashPage::kPersonal) return item_cursor_command(scene, items, held, save_cls, open, mouse_x, mouse_y);
    if (view.page == StashPage::kShared) {
        if (over_grid(scene.stash_layout[open.expansion ? 1 : 0], mouse_x, mouse_y)) return shared_grid_command(scene, view, held, open, mouse_x, mouse_y);
    } else if (over_stash_page(mouse_x, mouse_y)) {
        if (held) return { true, cmd::StashPut{ .page = view.page, .index = 0, .col = 0, .row = 0 } };
        return cell_command(stash, hit, open.ctrl);
    }
    // The inventory, the body and the belt as ever, but Ctrl sends an inventory item to the page that's open.
    auto beside = open;
    beside.stash = false;
    const auto& bag = scene.inv_layout[std::size_t(save_cls)];
    if (open.ctrl && !open.store && open.inv && !held && over_grid(bag, mouse_x, mouse_y)) {
        beside.ctrl = beside.shift = false;
        auto click = item_cursor_command(scene, items, held, save_cls, beside, mouse_x, mouse_y);
        if (const auto* picked = click.cmd ? std::get_if<cmd::ToCursor>(&*click.cmd) : nullptr)
            click.cmd = cmd::StashSend{ .page = view.page, .index = view.index, .item = picked->item };
        return click;
    }
    return item_cursor_command(scene, items, held, save_cls, beside, mouse_x, mouse_y);
}

void draw_held(std::vector<std::uint8_t>& framebuffer, const Scene& scene, const d2d::d2s::Item& item, int mouse_x, int mouse_y) {
    const auto* spr = scene.item_sprite(item);
    if (!spr || spr->frames_per_direction() == 0) return;
    const auto& pal = scene.act_pal.entries().empty() ? scene.pal : scene.act_pal;
    const auto& frame = spr->frame(0, 0);
    blit_sprite(framebuffer, frame, scene.item_pal(item, pal), mouse_x - int(frame.width) / 2, mouse_y - int(frame.height) / 2);
}

}  // namespace d2d::client
