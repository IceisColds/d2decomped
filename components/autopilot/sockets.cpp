// SPDX-License-Identifier: GPL-3.0-or-later
#include "sockets.hpp"

#include "crafting.hpp"
#include "gear.hpp"
#include "runewords.hpp"

#include <gamedata.hpp>
#include <item_gen.hpp>
#include <item_price.hpp>
#include <item_text.hpp>
#include <level.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>
#include <utility>
#include <vector>

namespace d2d::autopilot {

namespace {

using d2d::d2s::Item;
using d2d::game::World;
using Hero = d2d::game::World::Player;
namespace place = d2d::d2s::item_location;
namespace panel = d2d::d2s::item_panel;

constexpr std::array kResists{ d2d::d2s::kFireResist, d2d::d2s::kLightningResist, d2d::d2s::kColdResist, d2d::d2s::kPoisonResist };

bool stored(const Item& item) { return item.location == place::kStored && (item.panel == panel::kInventory || item.panel == panel::kStash); }

bool open_socket(const World& world, const Item& item) {
    return !world.by_hand.has(item) && item.location == place::kEquipped && item.identified && item.socketed && !item.runeword && int(item.socketed_items.size()) < item.sockets;
}

bool shares(const World& world, const Hero& hero) { return (hero.autopiloted || hero.offline_follower) && world.here(hero) && !hero.ghost && !hero.body && !hero.held; }

// The runes that are worth a socket and turn up by the handful, Tal to Amn, once the runewords have theirs; the
// jewels and the perfect gems the party picks up anyway.
bool spare_filler(const World& world, const Item& item) {
    if (!stored(item) || !item.identified || world.by_hand.has(item)) return false;
    const auto& tables = world.game_data->rules;
    const auto info = tables.item_info.find(item.code);
    if (info == tables.item_info.end()) return false;
    if (d2d::rules::type_is(tables, info->second.type, "rune")) return item.code >= "r07" && item.code <= "r11" && !rune_kept(world, item.code) && rune_spare(world, item.code) > 0;
    if (d2d::rules::type_is(tables, info->second.type, "jewl")) return item.quality == 4 || item.quality == 6;
    return (item.code.starts_with("gp") || item.code == "skz") && !sol_gem(world, item);
}

// What the hero's worn gear gives of each resistance.
std::array<int, 4> worn_resists(const World& world, const Hero& hero) {
    std::array<int, 4> sums{};
    const auto add = [&](const std::vector<d2d::d2s::ItemProp>& props) {
        for (const auto& prop : props)
            for (std::size_t kind = 0; kind < kResists.size(); ++kind)
                if (prop.stat == kResists[kind]) sums[kind] += int(prop.value);
    };
    for (const auto& item : hero.character.items) {
        if (item.location != place::kEquipped) continue;
        add(item.props);
        for (const auto& filler : item.socketed_items) add(d2d::rules::socket_props(world.game_data->rules, item, filler));
    }
    return sums;
}

}  // namespace

// d2d's own: parties went into Hell with resistances of -50 to -100, two or three empty sockets on them and half a
// dozen Ral, Ort and Thul runes in the bags.
std::vector<d2d::game::Command> fill_socket(World& world) {
    namespace cmd = d2d::game::cmd;
    auto& hero = *world.actor;
    if (!d2d::game::in_town(world.level) || !shares(world, hero) || !hero.character.expansion || hero.character.header.active_difficulty() < 1) return {};
    if (std::ranges::none_of(hero.character.items, [&](const Item& item) { return open_socket(world, item); })) return {};
    constexpr float kWorthwhile = 8.f;
    constexpr float kPerPoint = 0.2f;                 // a resistance the hero has less of goes first
    const auto resists = worn_resists(world, hero);
    const int level = int(hero.character.stats.get(d2d::d2s::kLevel));
    float best_gain = kWorthwhile;
    int target_id = -1, filler_id = -1;
    std::vector<Item>* from = nullptr;
    for (const auto& other : world.players) {
        if (!shares(world, *other)) continue;
        for (const auto& filler : other->character.items) {
            if (!spare_filler(world, filler)) continue;
            for (const auto& target : hero.character.items) {
                if (!open_socket(world, target)) continue;
                Item made = target;
                made.socketed_items.push_back(filler);
                made.socketed_items.back().location = place::kSocketed;
                if (d2d::game::required_level(*world.game_data, made, hero.character.header.cls) > level) continue;
                float gain = gear_score(world, hero, made) - gear_score(world, hero, target);
                if (gain < kWorthwhile) continue;
                for (const auto& prop : d2d::rules::socket_props(world.game_data->rules, target, filler))
                    for (std::size_t kind = 0; kind < kResists.size(); ++kind)
                        if (prop.stat == kResists[kind]) gain -= float(resists[kind]) * kPerPoint;
                if (gain <= best_gain) continue;
                best_gain = gain;
                target_id = target.id;
                filler_id = filler.id;
                from = &other->character.items;
            }
        }
    }
    if (filler_id < 0) return {};
    const auto found = std::ranges::find(*from, filler_id, &Item::id);
    if (from != &hero.character.items || found->panel != panel::kInventory) {
        const auto [column, row] = room_in(world, panel::kInventory, *found);
        if (column < 0) return {};
        auto gift = std::move(*found);
        from->erase(found);
        gift.panel = panel::kInventory;
        gift.column = column;
        gift.row = row;
        hero.character.items.push_back(std::move(gift));
    }
    return { cmd::ToCursor{ filler_id }, cmd::Socket{ target_id } };
}

}  // namespace d2d::autopilot
