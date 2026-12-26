// SPDX-License-Identifier: GPL-3.0-or-later
// ClientSession (session.hpp): the shared stash's strip of tabs in the stash window
// (panels/stash_pages.hpp): scrolling it, renaming a tab, and where a click goes.
// The rest is in this directory.
#include "session.hpp"

#include "items/cursor.hpp"
#include "panels/stash_pages.hpp"
#include "ui.hpp"

#include <ansi.hpp>
#include <log.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace d2d::client {

// Once the game's first player is in. Not in someone else's game: the stash is this machine's.
auto ClientSession::open_shared_stash() -> void {
    stash_shut.clear();
    if (!shared_stash || net_game || lan_client || !world.characters) return;
    stash_shut = world.open_stash();
    if (!stash_shut.empty()) d2d::log::warn("shared stash: {}; only the character's own stash this game", stash_shut);
}

auto ClientSession::stash_shown() const -> SharedStashShown { return { &view.stash, &stash_tabs, &world.grail_slots }; }

auto ClientSession::stash_page() const -> d2d::game::StashPage { return stash_strip_shown(view.stash) ? view.stash.page : d2d::game::StashPage::kPersonal; }

auto ClientSession::stash_name_field() const -> std::optional<std::array<int, 4>> { return stash_name_box(view.stash, stash_tabs); }

auto ClientSession::cursor_click(const OpenPanels& open, int mouse_x, int mouse_y) const -> CursorClick {
    return stash_window_command(*scene, stash_shown(), stash_tabs.first, character.items, held, std::max(character.character_class, 0), open, mouse_x, mouse_y);
}

// A name being typed takes every key: Enter or a click elsewhere keeps it, Esc drops it, and none
// of them shuts the stash.
auto ClientSession::drive_stash_tabs(Mouse& mouse, std::vector<SDL_Keycode>& keys) -> void {
    const bool shown = have_world && stash_open && !cube_open && stash_strip_shown(view.stash);
    if (!shown) { stash_tabs = {}; return; }
    if (gold_box || game_menu.open || chat_typing) { stash_tabs.naming = -1; return; }
    const int count = int(view.stash.tab_names.size());
    // The open tab in sight when it changes ("+" opens a new one), wherever the strip was scrolled to.
    const int opened = view.stash.page == d2d::game::StashPage::kShared ? view.stash.index : -1;
    const int follow = std::exchange(stash_tabs.followed, opened) != opened ? opened : -1;
    stash_tabs.first = stash_first_tab(stash_tabs.first, follow, count);

    const auto hit = stash_hit(view.stash, stash_tabs.first, mouse.x, mouse.y);
    if (stash_tabs.naming >= 0) {
        edit_tab_name(stash_tabs, d2d::tbl::box_units(typed), int(std::ranges::count(keys, SDLK_BACKSPACE)));
        const bool enter = std::ranges::contains(keys, SDLK_RETURN) || std::ranges::contains(keys, SDLK_KP_ENTER);
        const bool dropped = std::ranges::contains(keys, SDLK_ESCAPE);
        if (!dropped && (enter || mouse.press_this_frame || mouse.rpress_this_frame)) send(cmd::StashNameTab{ .index = stash_tabs.naming, .name = stash_tabs.name });
        if (dropped || enter || mouse.press_this_frame || mouse.rpress_this_frame) stash_tabs.naming = -1;
        keys.clear();
        typed.clear();
    }
    if (over_stash_strip(mouse.x, mouse.y) && mouse.wheel != 0) stash_tabs.first = stash_first_tab(stash_tabs.first - std::exchange(mouse.wheel, 0), -1, count);
    if (mouse.press_this_frame && (hit.hit == StashHit::kLeft || hit.hit == StashHit::kRight))
        stash_tabs.first = stash_first_tab(stash_tabs.first + (hit.hit == StashHit::kLeft ? -kStashTabsShown : kStashTabsShown), -1, count);
    // Not from a controller: it has nothing to type with.
    if (mouse.rpress_this_frame && hit.hit == StashHit::kTab && !pad_playing) {
        stash_tabs.naming = hit.index;
        stash_tabs.name = view.stash.tab_names[std::size_t(hit.index)];
        mouse.rpress_this_frame = false;
    }
}

}  // namespace d2d::client
