// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/loot_log.hpp"

#include <autopilot.hpp>
#include <d2s_items.hpp>
#include <evaluation.hpp>
#include <item_text.hpp>
#include <level.hpp>
#include <rules.hpp>

#include <algorithm>
#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace d2d::client {

using autopilot_ui::Colour;
using autopilot_ui::LootKind;
using autopilot_ui::LootRow;
using d2d::d2s::Item;
using d2d::game::World;

namespace {

constexpr int kLookTicks = 5;
constexpr std::string_view kGone = "Sold or used";

// The row's name and its colour, as the item's floor label has them.
void name_row(const World& world, const Item& item, LootRow& row) {
    const auto label = d2d::game::item_label(*world.game_data, item, world.lead().character.header.active_difficulty());
    const auto [red, green, blue] = d2d::game::text_rgb(label.colour);
    row.name = label.text.substr(std::min(label.text.find_first_not_of(' '), label.text.size()));     // one without a prefix starts with a space
    if (const auto grade = autopilot::grade_of(world.game_data->rules, item)) {
        const float highlight = autopilot::loot_filter().highlight;
        const bool marked = highlight >= 0 && grade->points >= highlight;
        row.name = std::format("{}[{:g}/{:g}] {}", marked ? "*" : "", grade->points, grade->maximum, row.name);
    }
    if (autopilot::magic_find_ring(item)) row.name.insert(0, "[MF] ");
    row.colour = { red, green, blue };
}

std::string_view place_of(const Item& item) {
    namespace location = d2d::d2s::item_location;
    namespace grid = d2d::d2s::item_panel;
    if (item.location == location::kEquipped) return "Worn";
    if (item.location == location::kBelt) return "Belt";
    if (item.location == location::kCursor) return "In hand";
    if (item.panel == grid::kStash) return "Stash";
    if (item.panel == grid::kCube) return "Cube";
    return "Bags";
}

}  // namespace

std::optional<LootKind> loot_kind(const d2d::game::GameData& game_data, const Item& item) {
    const auto& rules = game_data.rules;
    if (const auto base = rules.item_base.find(item.code); base != rules.item_base.end() && base->second.quest != 0) return std::nullopt;
    const auto info = rules.item_info.find(item.code);
    if (info == rules.item_info.end()) return std::nullopt;
    const auto is_a = [&](std::string_view type) { return d2d::rules::type_is(rules, info->second.type, std::string(type)); };
    if (is_a("rune")) return LootKind::rune;
    if (is_a("gem")) return LootKind::gem;
    if (item.quality == 7) return LootKind::unique;
    if (item.quality == 5) return LootKind::set;
    if (item.quality == 6 || item.quality == 8) return LootKind::rare;
    if (is_a("char") || is_a("jewl")) return LootKind::charm;
    return std::nullopt;
}

// Unit ids start over with each game, so what's left of the last one's finds is met again by seed and code
// (look). The seed alone won't do: a game's seeds start from its map's, so the same map gives them again.
void LootLog::enter(World& world, std::string_view character, const std::filesystem::path& history) {
    if (character != character_) {
        statistics.save();
        *this = {};
        character_ = character;
        statistics.open(character, history);
    }
    statistics.new_game();
    found_.clear();
    for (auto& had : followed_) had.id = -1;
    world.loot.on_taken = [this, &world](const d2d::game::Loot::Taken& taken) { take(world, taken); };
}

void LootLog::take(const World& world, const d2d::game::Loot::Taken& taken) {
    gold_ += taken.gold;
    if (!taken.put_down) statistics.gold(taken.gold);
    if (!taken.item) return;
    const Item& item = *taken.item;
    const auto kind = loot_kind(*world.game_data, item);
    if (!kind || (taken.put_down && !found_.contains(item.id))) return;
    const std::string& finder = world.actor->character.name;
    const auto [found, first] = found_.try_emplace(item.id, rows_.size());
    if (first) {
        LootRow row{ .kind = *kind, .finder = finder, .area = world.level ? world.level->name : std::string(), .now = "Bags" };
        row.target = statistics.active_target();
        statistics.pickup(finder, item.quality, item.code);
        if (item.identified && item.quality == 6 && item.code == "rin")
            statistics.ring(row.target, finder, autopilot::rare_ring_points(item));
        name_row(world, item, row);
        rows_.push_back(std::move(row));
        ++counts_[std::size_t(*kind)];
    }
    if (std::ranges::find(followed_, item.id, &Followed::id) == followed_.end())
        followed_.push_back({ found->second, item.id, item.uid, item.code, finder, item.identified });
}

void LootLog::follow(const World& world) {
    if (ticks_++ % kLookTicks == 0) look(world);
}

void LootLog::look(const World& world) {
    if (followed_.empty()) return;
    struct Seen { const Item* item = nullptr; std::string_view place, holder; };
    std::unordered_map<int, Seen> all;
    std::vector<Seen> unnumbered;                    // a new game numbers no item in a socket
    const auto see_one = [&](const Seen& seen) {
        if (seen.item->id < 0) unnumbered.push_back(seen);
        else all.try_emplace(seen.item->id, seen);
    };
    const auto see = [&](const Item& item, std::string_view place, std::string_view holder) {
        see_one({ &item, place, holder });
        for (const auto& inside : item.socketed_items) see_one({ &inside, "Socketed", holder });
    };
    for (const auto& player : world.players) {
        const auto& character = player->character;
        for (const auto& item : character.items) see(item, place_of(item), character.name);
        for (const auto& item : character.merc_items) see(item, "Hireling", character.name);
        if (player->held) see(*player->held, "In hand", character.name);
        for (const auto& corpse : player->corpses)
            for (const auto& item : corpse.items) see(item, "On a corpse", character.name);
    }
    for (const auto& lying : world.loot.ground) see(lying.item, "On the floor", {});

    const auto where = [](const Seen& seen, const LootRow& row) {
        return seen.holder.empty() || seen.holder == row.finder ? std::string(seen.place) : std::format("{}, {}", seen.place, seen.holder);
    };
    std::erase_if(followed_, [&](Followed& had) {
        // A save keeps no seed of a rune's or a gem's: one of its kind that no other row has, where it was if there is one.
        const auto same = [&](const Seen& seen) { return seen.item->code == had.code && (seen.item->uid == had.uid || seen.item->uid == 0); };
        LootRow& row = rows_[had.row];
        const Seen* met = nullptr;
        Seen again_inside{};
        if (const auto numbered = all.find(had.id); numbered != all.end()) met = &numbered->second;
        if (!met) {
            // From the last game, or back with a hero who was on the bench.
            const auto free = [&](const auto& other) { return !found_.contains(other.first) && same(other.second); };
            auto again = std::ranges::find_if(all, [&](const auto& other) { return free(other) && where(other.second, row) == row.now; });
            if (again == all.end()) again = std::ranges::find_if(all, free);
            if (again != all.end()) {
                met = &again->second;
                had.id = again->first;
                found_[had.id] = had.row;
            } else if (const auto inside = std::ranges::find_if(unnumbered, same); inside != unnumbered.end()) {
                again_inside = *inside;
                unnumbered.erase(inside);          // one row each
                met = &again_inside;
            }
        }
        if (!met) {
            // A hero gone to the bench took it along.
            if (std::ranges::none_of(world.players, [&](const auto& player) { return player->character.name == had.holder; })) return false;
            row.now = kGone;
            return true;
        }
        if (met->item->identified && !had.identified) {
            had.identified = true;
            if (met->item->quality == 6 && met->item->code == "rin")
                statistics.ring(row.target, row.finder, autopilot::rare_ring_points(*met->item));
            name_row(world, *met->item, row);
        }
        if (!met->holder.empty()) had.holder = met->holder;
        row.now = where(*met, row);
        return false;
    });
}

}  // namespace d2d::client
