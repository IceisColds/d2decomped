// SPDX-License-Identifier: GPL-3.0-or-later
#include "surplus.hpp"

#include "charms.hpp"
#include "gear.hpp"
#include "runewords.hpp"
#include "sharing.hpp"

#include <gamedata.hpp>
#include <materials.hpp>
#include <wear.hpp>

#include <algorithm>
#include <cstddef>
#include <ranges>
#include <utility>

namespace d2d::autopilot {

namespace {

using d2d::d2s::Item;
using d2d::game::StashPage;
using d2d::game::World;
namespace cmd = d2d::game::cmd;
namespace panel = d2d::d2s::item_panel;

bool room_for(const World& world, const d2d::game::StashTab& tab, const Item& item) {
    const auto& data = *world.game_data;
    const auto& layout = data.stash_layout[world.shared_stash->kind.expansion ? 1 : 0];
    std::vector<const Item*> placed;
    placed.reserve(tab.items.size());
    for (const auto& other : tab.items) placed.push_back(&other);
    const auto [width, height] = d2d::rules::item_size(data.rules, item.code);
    return d2d::rules::free_spot(data.rules, placed, layout.cols, layout.rows, width, height, true).first >= 0;
}

// Whether the acting hero would put it on, were it in the bags, or a mercenary has grown into a helm for the life it
// steals: a Tal Rasha's Horadric Crest found before his level 66 stayed in the stash for good.
bool would_wear(const World& world, const Item& item) {
    constexpr int kInMind = -7;                     // an id nobody's has: weighed as a find
    if (loose_charm(world, item)) return charm_carried(world, item);
    if (!loose_gear(world, item)) return false;
    if (leech_helm(world, item)) return true;
    auto find = item;
    find.id = kInMind;
    find.panel = panel::kInventory;
    return wear_gain(world, find) > 0.f;
}

}  // namespace

bool shares_out(const World& world) { return world.shared_stash && world.lead().autopiloted && world.shares_stash(world.lead()); }

bool surplus(const World& world, const Item& item) {
    return shares_out(world) && (keepsake(item) || prize_base(world, item) || room_in(world, panel::kStash, item).first < 0);
}

std::vector<d2d::game::Command> send_surplus(const World& world, const Item& item) {
    const auto& stash = *world.shared_stash;
    if (d2d::rules::material_slot(item.code, stash.kind.expansion)) return { cmd::StashSend{ .page = StashPage::kMaterials, .index = 0, .item = item.id } };
    const auto tab = std::ranges::find_if(stash.tabs, [&](const auto& one) { return one.name == kSurplusTab && room_for(world, one, item); });
    const int index = int(tab - stash.tabs.begin());
    std::vector<d2d::game::Command> orders;
    if (tab == stash.tabs.end()) {
        orders.emplace_back(cmd::StashAddTab{});
        orders.emplace_back(cmd::StashNameTab{ .index = index, .name = kSurplusTab });
    }
    orders.emplace_back(cmd::StashSend{ .page = StashPage::kShared, .index = index, .item = item.id });
    return orders;
}

// d2d's own: what the leader's stash held went to the others as they grew into it (share_gear), but never to the leader.
Fetch grown_into(World& world) {
    auto& lead = world.lead();
    if (!lead.autopiloted || lead.held) return {};
    auto& before = *world.actor;
    world.act_as(lead);
    Fetch fetch;
    for (const auto& item : lead.character.items) {
        if (item.panel != panel::kStash || !would_wear(world, item)) continue;
        const auto [column, row] = room_in(world, panel::kInventory, item);
        if (column < 0) continue;
        fetch = { item.id, { cmd::ToCursor{ item.id }, cmd::ToGrid{ panel::kInventory, column, row } } };
        break;
    }
    if (fetch.item < 0 && shares_out(world))
        for (const auto& tab : world.shared_stash->tabs) {
            if (tab.name != kSurplusTab) continue;
            for (const auto& item : tab.items) {
                world.act_as(lead);
                if (room_in(world, panel::kInventory, item).first < 0) continue;
                const bool wanted = std::ranges::any_of(world.players, [&](const auto& hero) {
                    if (!shares_gear(world, *hero)) return false;
                    world.act_as(*hero);
                    return would_wear(world, item);
                });
                if (!wanted) continue;
                fetch = { item.id, { cmd::StashTake{ .page = StashPage::kShared, .item = item.id, .code = {}, .to_bag = true } } };
                break;
            }
            if (fetch.item >= 0) break;
        }
    world.act_as(before);
    return fetch;
}

}  // namespace d2d::autopilot
