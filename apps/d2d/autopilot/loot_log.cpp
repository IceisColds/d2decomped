// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/loot_log.hpp"

#include <autopilot.hpp>
#include <d2s_items.hpp>
#include <evaluation.hpp>
#include <item_text.hpp>
#include <level.hpp>
#include <rules.hpp>

#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <iomanip>
#include <sstream>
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

// A slot's item as the game names it, which often isn't what its table row says; `key` when the strings have none.
std::string shown_name(const World& world, const d2d::rules::GrailSlot& slot, const std::string& key) {
    Item item;
    item.code = slot.code;
    item.identified = true;
    const bool unique = slot.kind == d2d::rules::GrailKind::kUnique;
    item.quality = unique ? 7 : 5;
    (unique ? item.unique_id : item.set_id) = slot.row;
    const auto text = d2d::game::item_label(*world.game_data, item, 0).text;
    const auto start = text.find_first_not_of(' ');
    return start == std::string::npos ? key : text.substr(start);
}

void add_find(GrailEntry& entry, const GrailFind& find, bool ethereal) {
    if (!entry.copies || find.millis < entry.first.millis) entry.first = find;
    ++entry.copies;
    if (!ethereal) return;
    if (!entry.ethereal || find.millis < entry.first_ethereal.millis) entry.first_ethereal = find;
    ++entry.ethereal;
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

// Keep history independent of the physical stash. Store table keys, never the
// category's display position, which moves when another slot becomes available.
void LootLog::open_grail(const World& world, const std::filesystem::path& history) {
    const auto& tables = world.game_data->rules;
    grail_ = d2d::rules::grail_of(tables, expansion_);
    for (const auto& slot : grail_.slots) {
        // The stash catalog ends with runes. Keep the unique and set slot indices.
        if (slot.kind == d2d::rules::GrailKind::kRune) break;
        const auto& rows = slot.kind == d2d::rules::GrailKind::kUnique ? tables.uniques : tables.sets;
        const auto& name = rows[std::size_t(slot.row)].index;
        grail_keys_.push_back(name.empty() ? slot.code : name);
        collection.push_back({ shown_name(world, slot, grail_keys_.back()), std::string(grail_.categories[std::size_t(slot.category)]) });
    }
    if (history.empty()) return;
    grail_path_ = history.parent_path() / std::format("grail-{}-{}.log", expansion_ ? "expansion" : "classic",
                                                      hardcore_ ? "hc" : "sc");
    std::ifstream input(grail_path_);
    if (!input) {
        std::error_code error;
        grail_warning = std::filesystem::exists(grail_path_, error) || error;
        return;
    }
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty()) continue;
        std::istringstream record(line);
        int quality = 0, number = 0;
        bool ethereal = false;
        std::string code, name;
        GrailFind find;
        if (!(record >> quality >> number >> code >> std::quoted(name) >> ethereal >> find.millis >> find.difficulty
                     >> std::quoted(find.hero) >> std::quoted(find.area)) ||
            (quality != 5 && quality != 7) || find.difficulty < 0 || find.difficulty > 2 || find.millis <= 0) {
            grail_warning = true;
            continue;
        }
        if (!(record >> std::ws).eof() &&
            (!(record >> std::quoted(find.leader) >> std::quoted(find.target)) || !(record >> std::ws).eof())) {
            grail_warning = true;
            continue;
        }
        const auto kind = quality == 7 ? d2d::rules::GrailKind::kUnique : d2d::rules::GrailKind::kSet;
        const auto match = grail_.by_row.find({ kind, number });
        if (match == grail_.by_row.end()) { grail_warning = true; continue; }
        const auto index = std::size_t(match->second);
        if (grail_.slots[index].code == code && grail_keys_[index] == name) add_find(collection[index], find, ethereal);
        else grail_warning = true;
    }
    if (input.bad()) grail_warning = true;
}

void LootLog::identify(const Item& item, std::size_t row) {
    const auto pending = pending_.find(row);
    if (pending == pending_.end() || !item.identified) return;
    GrailFind find = std::move(pending->second);
    pending_.erase(pending);
    const int index = d2d::rules::grail_slot(grail_, item);
    if (index < 0 || std::size_t(index) >= collection.size()) return;
    record_find(item, find, std::size_t(index));
}

void LootLog::import_stash(const World& world) {
    const auto& character = world.lead().character;
    if (character.header.expansion() != expansion_ || character.header.hardcore() != hardcore_) return;

    // History has no stable item IDs. Each variant's simultaneous stash count is
    // a lower bound, never a delta. Moving or removing an item cannot erase credit.
    struct Count { int regular = 0, ethereal = 0; };
    std::vector<Count> seen(collection.size());
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    // Empty finder marks an import. The time records observation, not acquisition.
    const GrailFind source{ std::chrono::duration_cast<std::chrono::milliseconds>(now).count(), 0, "", "Stash" };
    const auto scan = [&](const Item& item) {
        if (item.quality != 5 && item.quality != 7) return;
        const int slot = d2d::rules::grail_slot(grail_, item);
        if (slot < 0 || std::size_t(slot) >= collection.size()) return;
        const auto index = std::size_t(slot);
        if (grail_.slots[index].code != item.code) return;
        const auto& entry = collection[index];
        const int known = item.ethereal ? entry.ethereal : entry.copies - entry.ethereal;
        auto& count = item.ethereal ? seen[index].ethereal : seen[index].regular;
        if (++count > known) record_find(item, source, index);
    };
    for (const auto& item : character.items)
        if (item.location == d2d::d2s::item_location::kStored && item.panel == d2d::d2s::item_panel::kStash) scan(item);
    if (const auto& stash = world.shared_stash; stash && stash->kind.expansion == expansion_ && stash->kind.hardcore == hardcore_) {
        for (const auto& tab : stash->tabs)
            for (const auto& item : tab.items) scan(item);
        for (const auto& item : stash->grail) scan(item);
    }
}

void LootLog::record_find(const Item& item, const GrailFind& find, std::size_t index) {
    const auto& slot = grail_.slots[index];
    if (item.code != slot.code) return;
    auto& entry = collection[index];
    add_find(entry, find, item.ethereal);
    if (grail_path_.empty()) return;
    // A leading newline isolates a previous interrupted write.
    std::ofstream output(grail_path_, std::ios::app);
    output << '\n' << item.quality << ' ' << slot.row << ' ' << item.code << ' ' << std::quoted(grail_keys_[std::size_t(index)]) << ' '
           << item.ethereal << ' ' << find.millis << ' ' << find.difficulty << ' ' << std::quoted(find.hero) << ' '
           << std::quoted(find.area) << ' ' << std::quoted(find.leader) << ' ' << std::quoted(find.target) << '\n';
    output.close();
    if (!output) grail_warning = true;
}

// Unit ids start over with each game, so what's left of the last one's finds is met again by seed and code
// (look). The seed alone won't do: a game's seeds start from its map's, so the same map gives them again.
void LootLog::enter(World& world, std::string_view character, const std::filesystem::path& history) {
    const auto& header = world.lead().character.header;
    if (character != character_ || header.expansion() != expansion_ || header.hardcore() != hardcore_) {
        statistics.save();
        *this = {};
        character_ = character;
        expansion_ = header.expansion();
        hardcore_ = header.hardcore();
        statistics.open(character, history);
        open_grail(world, history);
    }
    expeditions.enter();
    statistics.new_game();
    recap.commentary.new_game();
    candidate_ = -1;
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
        if (*kind == LootKind::unique || *kind == LootKind::set) {
            const auto now = std::chrono::system_clock::now().time_since_epoch();
            pending_[rows_.size()] = { std::chrono::duration_cast<std::chrono::milliseconds>(now).count(),
                                       world.lead().character.header.active_difficulty(), finder, row.area, character_, statistics.active_target() };
        }
        row.high_rune = *kind == LootKind::rune && item.code.size() == 3 && item.code >= "r26" && item.code <= "r33"
                        && item.code[2] >= '0' && item.code[2] <= '9';
        if (row.high_rune) row.rune_number = (item.code[1] - '0') * 10 + item.code[2] - '0';
        row.target = statistics.active_target();
        const auto high = statistics.session().high_runes;
        statistics.pickup(finder, item.quality, item.code);
        if (!row.target.empty() && (*kind == LootKind::unique || *kind == LootKind::set || statistics.session().high_runes > high))
            recap.find(rows_.size(), row.area);
        if (item.identified && item.quality == 6 && item.code == "rin")
            statistics.ring(row.target, finder, autopilot::rare_ring_points(item));
        name_row(world, item, row);
        if (!row.target.empty()) expeditions.find(rows_.size(), item.quality, item.code);
        rows_.push_back(std::move(row));
        ++counts_[std::size_t(*kind)];
    }
    if (item.identified) identify(item, found->second);
    if (std::ranges::find(followed_, item.id, &Followed::id) == followed_.end())
        followed_.push_back({ found->second, item.id, item.uid, item.code, finder, item.identified });
}

void LootLog::watch_decision(const World& world, const autopilot::Decision& decision) {
    candidate_ = -1;
    auto& voice = recap.commentary;
    if (!voice.enabled() || statistics.active_target().empty() || decision.action != autopilot::ClientAction::none) return;
    voice.observe(decision.status.decision, statistics.session().active_ms);
    const int id = autopilot_ui::equip_candidate(decision.commands);
    if (id < 0) return;
    const auto& items = world.lead().character.items;
    const auto found = std::ranges::find(items, id, &Item::id);
    if (found != items.end() && found->location == d2d::d2s::item_location::kStored
        && found->panel == d2d::d2s::item_panel::kInventory) candidate_ = id;
}

void LootLog::follow(const World& world) {
    // A command can fail. Confirm the same unit went from the leader's bag to a body slot this step.
    if (const int id = std::exchange(candidate_, -1); id >= 0 && world.game_data) {
        const auto& leader = world.lead().character;
        const auto found = std::ranges::find(leader.items, id, &Item::id);
        if (found != leader.items.end() && found->location == d2d::d2s::item_location::kEquipped) {
            const auto label = d2d::game::item_label(*world.game_data, *found, leader.header.active_difficulty());
            recap.commentary.equipped(label.text, statistics.session().active_ms);
        }
    }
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
            identify(*met->item, had.row);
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
