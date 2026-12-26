// SPDX-License-Identifier: GPL-3.0-or-later
// The World (world.hpp): the shared stash (a d2d addition, deviations.md),
// its commands and what a player sees of it. game.exe has none of this.
// Its items are apart from every character's: an item is in the stash, in
// a player's things or in a hand, never in two of them.
#include "world.hpp"

#include "gamedata.hpp"
#include "inventory.hpp"
#include "item_text.hpp"
#include "level.hpp"
#include "protocol.hpp"
#include "save_journal.hpp"
#include "shared_stash.hpp"

#include <d2s_items.hpp>
#include <item_list.hpp>
#include <log.hpp>
#include <rules.hpp>
#include <wear.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace d2d::game {

namespace {

namespace place = d2d::d2s::item_location;
namespace panel = d2d::d2s::item_panel;

StashKind kind_of(const Character& character) { return { .hardcore = character.header.hardcore(), .expansion = character.expansion }; }

// The original's quest items stay with their character (one each, tied to
// that character's quests), as does the Cube, which can hold others.
bool stays_personal(const d2d::rules::Tables& tables, const d2d::d2s::Item& item) {
    const auto base = tables.item_base.find(item.code);
    return item.code == "box" || (base != tables.item_base.end() && base->second.quest != 0);
}

// Does its save form read back as the same item? One that doesn't would
// make the whole stash's file unreadable.
bool keeps(const d2d::d2s::Item& item, const d2d::d2s::ItemTables& tables) {
    try {
        std::vector<std::byte> bytes;
        d2d::d2s::write_item_list(bytes, { item }, tables);
        std::size_t offset = 0;
        const auto back = d2d::d2s::read_item_list(bytes, offset, tables);
        return offset == bytes.size() && back.size() == 1 && back[0].code == item.code;
    } catch (const std::exception&) {
        return false;
    }
}

// A tab's name as typed: whole UTF-8 letters, no control characters, 15 of them.
std::string tab_name(std::string_view typed) {
    constexpr int kLetters = 15;
    std::string out;
    int letters = 0;
    for (std::size_t at = 0; at < typed.size() && letters < kLetters;) {
        const auto first = std::uint8_t(typed[at]);
        const std::size_t length = first < 0x80 ? 1 : first >= 0xc2 && first < 0xe0 ? 2 : first >= 0xe0 && first < 0xf0 ? 3 : first >= 0xf0 && first < 0xf5 ? 4 : 0;
        const auto letter = typed.substr(at, length);
        const bool whole = length > 0 && letter.size() == length
            && std::ranges::all_of(letter.substr(1), [](char byte) { return (std::uint8_t(byte) & 0xc0) == 0x80; });
        if (!whole) { ++at; continue; }
        at += length;
        if (first < 0x20 || first == 0x7f) continue;
        out += letter;
        ++letters;
    }
    return out;
}

// The actor's hands on the stash.
struct StashMover {
    World& world;
    SharedStash& stash;
    std::uint32_t now_ms;

    [[nodiscard]] const d2d::rules::Tables& tables() const { return world.game_data->rules; }
    [[nodiscard]] const GameData::InvLayout& grid() const { return world.game_data->stash_layout[stash.kind.expansion ? 1 : 0]; }
    [[nodiscard]] StashTab* tab(int index) const { return index >= 0 && std::size_t(index) < stash.tabs.size() ? &stash.tabs[std::size_t(index)] : nullptr; }
    [[nodiscard]] StashTab* tab_with(int item) const {
        const auto found = std::ranges::find_if(stash.tabs, [&](const StashTab& candidate) { return std::ranges::contains(candidate.items, item, &d2d::d2s::Item::id); });
        return item < 0 || found == stash.tabs.end() ? nullptr : &*found;
    }
    void refuse() const { world.class_cue("impossible_1", now_ms); }
    void cue(const std::string& sound) const { world.cues.cue(sound, now_ms, world.actor->player.x, world.actor->player.y); }
    [[nodiscard]] bool may_enter(const d2d::d2s::Item& item) const {
        return !stays_personal(tables(), item) && keeps(item, *world.game_data->item_tables);
    }

    void show(const cmd::StashShow& page) const {
        if (page.page == StashPage::kShared && !tab(page.index)) return;
        world.actor->stash_page = page.page;
        world.actor->stash_index = std::max(page.index, 0);
    }

    void put(const cmd::StashPut& onto) const {
        auto& held = world.actor->held;
        StashTab* const into = onto.page == StashPage::kShared ? tab(onto.index) : nullptr;
        if (!held || !into) return;
        if (!may_enter(*held)) { refuse(); return; }
        const auto& layout = grid();
        // The one a swap would hand over: as if picked up.
        const auto under = d2d::rules::held_on_grid(tables(), into->items, *held, panel::kStash, layout.cols, layout.rows, onto.col, onto.row, 0, 0);
        const auto covered = std::ranges::find(into->items, under.target, &d2d::d2s::Item::id);
        if (under.target >= 0 && covered != into->items.end() && !world.loot.may_take(*covered)) { refuse(); return; }
        const auto sound = item_sound(*world.game_data, *held, false);
        if (d2d::rules::put_in_grid(tables(), into->items, held, panel::kStash, layout.cols, layout.rows, onto.col, onto.row)) cue(sound);
    }

    // `items[index]` into the hand or the inventory; false: it stays.
    bool give(std::vector<d2d::d2s::Item>& items, std::size_t index, bool to_bag) const {
        auto& player = *world.actor;
        if (!to_bag && player.held) return false;
        if (!world.loot.may_take(items[index])) { refuse(); return false; }
        const auto sound = item_sound(*world.game_data, items[index], true);
        if (!to_bag) {
            if (!d2d::rules::pick_up(items, player.held, index)) return false;
            cue(sound);
            return true;
        }
        const auto had = world.item_ids_now();
        const auto quantities = world.item_quantities_now();
        const auto& bag = world.game_data->inv_layout[std::size_t(player.character.header.cls)];
        const auto taken = d2d::rules::pick_up(tables(), player.character.items, items[index], bag.cols, bag.rows, 0);
        world.tome_add_new(had);
        world.tome_add_grown(quantities);
        if (taken == d2d::rules::Pickup::kNoRoom) world.class_cue("cantcarry_1", now_ms);
        if (taken != d2d::rules::Pickup::kGone) return false;
        items.erase(items.begin() + std::ptrdiff_t(index));
        cue(sound);
        return true;
    }

    void take(const cmd::StashTake& wanted) const {
        if (wanted.page != StashPage::kShared) return;
        if (StashTab* const from = tab_with(wanted.item)) {
            const auto found = std::ranges::find(from->items, wanted.item, &d2d::d2s::Item::id);
            give(from->items, std::size_t(found - from->items.begin()), wanted.to_bag);
        }
    }

    void send(const cmd::StashSend& sent) const {
        auto& items = world.actor->character.items;
        const auto found = std::ranges::find(items, sent.item, &d2d::d2s::Item::id);
        if (sent.item < 0 || found == items.end() || found->location != place::kStored || found->panel != panel::kInventory) return;
        StashTab* const into = sent.page == StashPage::kShared ? tab(sent.index) : nullptr;
        if (!into) return;
        if (!may_enter(*found)) { refuse(); return; }
        std::vector<const d2d::d2s::Item*> placed;
        placed.reserve(into->items.size());
        for (const auto& item : into->items) placed.push_back(&item);
        const auto [width, height] = d2d::rules::item_size(tables(), found->code);
        const auto [column, row] = d2d::rules::free_spot(tables(), placed, grid().cols, grid().rows, width, height, true);
        if (column < 0) { refuse(); return; }
        cue(item_sound(*world.game_data, *found, false));
        world.tome_remove(*found);
        auto& moved = into->items.emplace_back(std::move(*found));
        items.erase(found);
        moved.panel = panel::kStash;
        moved.column = column;
        moved.row = row;
    }

    void stack(const cmd::StashStack& onto) const {
        auto& held = world.actor->held;
        StashTab* const with = tab_with(onto.item);
        if (!held || !with) return;
        auto& target = *std::ranges::find(with->items, onto.item, &d2d::d2s::Item::id);
        if (!d2d::rules::stack_takes(tables(), *held, target)) return;
        cue(item_sound(*world.game_data, *held, false));
        d2d::rules::stack_onto(tables(), target, held);
    }

    void add_tab() const {
        stash.tabs.emplace_back();
        show({ .page = StashPage::kShared, .index = int(stash.tabs.size()) - 1 });
    }

    void name_tab(const cmd::StashNameTab& named) const { if (StashTab* const renamed = tab(named.index)) renamed->name = tab_name(named.name); }
};

}  // namespace

auto World::open_stash() -> std::string {
        close_stash();
        if (!characters) return "characters aren't saved here";
        if (!game_data->item_tables) return "no item tables";
        const auto kind = kind_of(lead().character);
        auto lock = StashLock::take(characters->dir, kind);
        if (!lock) return "another d2d has the shared stash open";
        if (finish_journal(characters->dir) == JournalResult::kPending) return "the last save isn't whole yet";
        auto loaded = load_stash(characters->dir, kind, *game_data->item_tables);
        if (!loaded) return loaded.error();
        const auto number = [&](std::vector<d2d::d2s::Item>& items) { for (auto& item : items) item.id = loot.next_id++; };
        for (auto& tab : loaded->tabs) number(tab.items);
        for (auto& [code, pile] : loaded->materials) number(pile);
        number(loaded->grail);
        shared_stash = std::move(*loaded);
        stash_lock = std::move(*lock);
        return {};
    }

auto World::close_stash() -> void {
        shared_stash.reset();
        stash_lock.reset();
        for (auto& player : players) { player->stash_page = StashPage::kPersonal; player->stash_index = 0; }
    }

auto World::stash_view() const -> StashView {
        StashView view;
        // A LAN joiner's character is saved on their machine, the stash on this one: a move between them could not be saved as one.
        if (!shared_stash || actor->own_screen || kind_of(actor->character) != shared_stash->kind) return view;
        view.available = true;
        view.page = actor->stash_page;
        view.index = actor->stash_index;
        for (const auto& tab : shared_stash->tabs) view.tab_names.push_back(tab.name);
        if (view.page == StashPage::kShared) {
            view.index = std::clamp(view.index, 0, int(shared_stash->tabs.size()) - 1);
            view.items = shared_stash->tabs[std::size_t(view.index)].items;
        }
        return view;
    }

// A click on it reaches here from a client's stash window, which is only
// open at the stash: the town and the rest are asked again, as the game
// asks for any command.
auto World::stash_command(const Command& command, std::uint32_t now_ms) -> bool {
        const auto does = [&](const auto& run) {
            const bool may = shared_stash && !actor->own_screen && !actor->ghost && !fight.dead() && in_town(level) && kind_of(actor->character) == shared_stash->kind;
            if (may) run(StashMover{ .world = *this, .stash = *shared_stash, .now_ms = now_ms });
            return true;
        };
        if (const auto* page = std::get_if<cmd::StashShow>(&command)) return does([&](const StashMover& mover) { mover.show(*page); });
        if (const auto* onto = std::get_if<cmd::StashPut>(&command)) return does([&](const StashMover& mover) { mover.put(*onto); });
        if (const auto* wanted = std::get_if<cmd::StashTake>(&command)) return does([&](const StashMover& mover) { mover.take(*wanted); });
        if (const auto* sent = std::get_if<cmd::StashSend>(&command)) return does([&](const StashMover& mover) { mover.send(*sent); });
        if (const auto* stacked = std::get_if<cmd::StashStack>(&command)) return does([&](const StashMover& mover) { mover.stack(*stacked); });
        if (std::holds_alternative<cmd::StashAddTab>(command)) return does([](const StashMover& mover) { mover.add_tab(); });
        if (const auto* named = std::get_if<cmd::StashNameTab>(&command)) return does([&](const StashMover& mover) { mover.name_tab(*named); });
        return false;
    }

}  // namespace d2d::game
