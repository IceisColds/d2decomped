// SPDX-License-Identifier: GPL-3.0-or-later
#include "../by_hand.hpp"

#include "../world.hpp"

#include <character_store.hpp>
#include <log.hpp>
#include <save_file.hpp>

#include <algorithm>
#include <array>
#include <fstream>
#include <ios>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace d2d::game {

namespace {

using d2d::d2s::Item;
namespace panel = d2d::d2s::item_panel;

// Weapons, armor, rings, amulets, charms and jewels. ponytail: potions, runes and gems have no fingerprint in a save
// (d2s_items.hpp's simple items), so those aren't told apart.
bool is_gear(const World& world, const Item& item) {
    const auto& tables = world.game_data->rules;
    const auto* info = d2d::rules::info_of(tables, item);
    if (!info || item.uid == 0 || d2d::rules::type_is(tables, info->type, "bowq") || d2d::rules::type_is(tables, info->type, "xboq")) return false;
    return info->kind != 0 || std::ranges::any_of(std::array{ "ring", "amul", "char", "jewl" }, [&](const char* type) { return d2d::rules::type_is(tables, info->type, type); });
}

bool write(const ByHand& record) {
    if (record.file.empty()) return false;
    const auto text = record.marks();
    const auto why = d2d::d2s::write_file_atomic(record.file, std::as_bytes(std::span(text)));
    if (!why.empty()) d2d::log::warn("by hand: {}", why);
    return why.empty();
}

const Item* among(const std::vector<Item>& items, int id) {
    const auto found = std::ranges::find(items, id, &Item::id);
    return id < 0 || found == items.end() ? nullptr : &*found;
}

}  // namespace

bool ByHand::set_camp_lock(std::uint32_t print, bool enabled) {
    if (!print || file.empty()) return false;
    auto next = *this;
    next.lock(print, enabled);
    if (!write(next)) return false;
    *this = std::move(next);
    return true;
}

bool ByHand::has(const Item& item) const { return item.uid != 0 && gear.contains(item.uid); }

void open_by_hand(World& world, bool played) {
    auto& record = world.by_hand;
    record = {};
    const auto& lead = world.lead();
    const auto* store = world.store_of(lead);
    if (!store || lead.own_screen || lead.character.name.empty()) return;
    record.file = store->dir / (lead.character.name + ".byhand");
    std::error_code error;
    if (std::filesystem::exists(record.file, error)) {
        std::ifstream file(record.file, std::ios::binary);
        for (std::string line; std::getline(file, line);) record.read_mark(line);
        if (file.bad() || !file.eof()) record.file.clear();
        return;
    }
    if (error) record.file.clear();
    if (error || !played) return;
    for (const auto& item : lead.character.items)
        if (item.panel == panel::kStash && is_gear(world, item)) record.gear.insert(item.uid);
    write(record);
}

void note_by_hand(World& world, int player_id, const Command& command) {
    auto& record = world.by_hand;
    const auto* player = world.player_by_id(player_id);
    if (!player) return;
    const auto keep = [&](const Item* item) {
        if (item && is_gear(world, *item) && record.gear.insert(item->uid).second) write(record);
    };
    const auto forget = [&](const Item* item) {
        if (item && record.gear.erase(item->uid) > 0) {
            record.locked.erase(item->uid);
            write(record);
        }
    };
    // The hand's: a click on it can come before the World has taken the last one, so what was asked for first.
    const auto hand = [&]() -> const Item* {
        if (const auto* asked = among(player->character.items, record.in_hand)) return asked;
        return player->held ? &*player->held : nullptr;
    };
    if (const auto* pickup = std::get_if<cmd::Pickup>(&command)) {
        for (const auto& lying : world.loot.ground)
            if (lying.id == pickup->item && lying.gold == 0) keep(&lying.item);
    } else if (const auto* taken = std::get_if<cmd::ToCursor>(&command)) {
        record.in_hand = taken->item;
    } else if (const auto* put = std::get_if<cmd::ToGrid>(&command)) {
        if (put->panel == panel::kStash) keep(hand());
        record.in_hand = -1;
    } else if (std::holds_alternative<cmd::ToBody>(command) || std::holds_alternative<cmd::StashPut>(command) || std::holds_alternative<cmd::MercItem>(command)) {
        keep(hand());
        record.in_hand = -1;
    } else if (const auto* worn = std::get_if<cmd::EquipFromBag>(&command)) {
        keep(among(player->character.items, worn->item));
    } else if (const auto* sent = std::get_if<cmd::StashSend>(&command)) {
        keep(among(player->character.items, sent->item));
    } else if (const auto* back = std::get_if<cmd::StashTake>(&command); back && world.shared_stash) {
        for (const auto& tab : world.shared_stash->tabs) keep(among(tab.items, back->item));
    } else if (const auto* buy = std::get_if<cmd::Buy>(&command)) {
        for (const auto& page : player->store.tabs) keep(among(page, buy->item));
    } else if (const auto* sold = std::get_if<cmd::Sell>(&command)) {
        if (player->store.npc < 0) return;                     // the shop's shut: it stays theirs
        const auto* item = among(player->character.items, sold->item);
        forget(item ? item : hand());
        record.in_hand = -1;
    } else if (const auto* dropped = std::get_if<cmd::Drop>(&command)) {
        if (player->ghost || player->body) return;
        if (const auto* item = hand(); item && item->id == dropped->item) forget(item);
        record.in_hand = -1;
    }
}

}  // namespace d2d::game
