// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot.hpp"

#include <d2s_items.hpp>
#include <level.hpp>
#include <level_ids.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace d2d::autopilot {

std::string_view mode_label(Mode mode, bool paused, bool enabled) {
    if (!enabled) return "Off";
    if (paused) return "Paused";
    return mode == Mode::farming ? "Auto: Farming" : "Auto: Leveling";
}

std::string_view difficulty_label(int difficulty) {
    if (difficulty == 1) return "Nightmare";
    if (difficulty == 2) return "Hell";
    return "Normal";
}

std::string_view phase_label(Phase phase) {
    switch (phase) {
    case Phase::town: return "town";
    case Phase::travel: return "travel";
    case Phase::combat: return "combat";
    case Phase::loot: return "loot";
    case Phase::quest: return "quest";
    case Phase::chicken: return "chicken";
    case Phase::recover: return "recover";
    case Phase::farm: return "farm";
    case Phase::restart: return "restart";
    case Phase::idle: break;
    }
    return "idle";
}

Snapshot snapshot_from(d2d::game::World& world) {
    Snapshot snap;
    snap.world = &world;
    snap.game_data = world.game_data;
    if (!world.level || world.players.empty()) return snap;
    const auto& lead = *world.actor;
    const auto& stats = lead.character.stats;
    snap.character_class = std::clamp(lead.character.character_class, 0, 6);
    snap.level = int(stats.get(d2d::d2s::kLevel));
    snap.difficulty = std::clamp(lead.character.header.active_difficulty(), 0, 2);
    snap.level_id = world.level->id;
    snap.act = d2d::rules::level_ids::act_of(snap.level_id);
    snap.x = float(lead.player.x);
    snap.y = float(lead.player.y);
    snap.dead = world.fight.dead();
    snap.in_town = d2d::game::in_town(world.level);
    snap.walking = lead.player.walking;
    snap.running = lead.running;
    // The Paladin companion (docs/companions.md) takes the hireling's place.
    snap.merc_hired = lead.companion.hired || lead.character.header.merc_seed != 0;
    snap.merc_dead = lead.companion.hired ? lead.companion.dead : lead.character.header.merc_dead;
    snap.merc_alive = snap.merc_hired && !snap.merc_dead;
    snap.store_open = lead.store.npc >= 0;
    snap.store_npc = lead.store.npc;
    snap.store_hc_idx = lead.store.hc_idx;
    snap.life = stats.fixed(d2d::d2s::kLife);
    snap.max_life = std::max<std::int64_t>(stats.fixed(d2d::d2s::kMaxLife), 1);
    snap.mana = stats.fixed(d2d::d2s::kMana);
    snap.max_mana = std::max<std::int64_t>(stats.fixed(d2d::d2s::kMaxMana), 1);
    snap.strength = stats.get(d2d::d2s::kStr);
    snap.dexterity = stats.get(d2d::d2s::kDex);
    snap.energy = stats.get(d2d::d2s::kEne);
    snap.vitality = stats.get(d2d::d2s::kVit);
    snap.stat_points = stats.get(d2d::d2s::kStatPts);
    snap.skill_points = stats.get(d2d::d2s::kSkillPts);
    snap.gold = stats.get(d2d::d2s::kGold);
    snap.skills = stats.skills;
    snap.quests = lead.character.header.quests[std::size_t(snap.difficulty)];
    for (std::size_t index = 0; index < world.level->npcs.size(); ++index) {
        const auto& npc = world.level->npcs[index];
        float npc_x = npc.x, npc_y = npc.y;
        if (index < world.npc_states.size()) {
            npc_x = float(world.npc_states[index].x);
            npc_y = float(world.npc_states[index].y);
        }
        snap.npcs.push_back({ int(index), npc.hc_idx, npc.object_id, npc.operate_fn, npc_x, npc_y, npc.door });
    }
    for (const auto& item : lead.character.items)
        snap.items.push_back({ item.id, item.quality, item.location, item.location == d2d::d2s::item_location::kBelt ? item.column : item.slot, item.panel, item.sockets,
                               item.durability, item.max_durability, item.ilvl, item.code,
                               item.identified, item.socketed, item.ethereal, item.runeword, item.quantity });
    if (snap.store_open) {
        for (const auto& tab : lead.store.tabs)
            for (const auto& good : tab)
                snap.store.push_back({ good.id, good.code });
    }
    return snap;
}

d2d::game::Character rejoining(d2d::game::World& world, int difficulty) {
    world.act_as(world.lead());
    return rejoining_member(world, difficulty);
}

d2d::game::Character rejoining_member(d2d::game::World& world, int difficulty) {
    auto header = world.save_header();                       // the hand's item goes back in the bags first
    const auto& lead = *world.actor;
    d2d::game::Character again = lead.character;
    again.stats = world.fight.own_stats();
    if (const auto* corpse = world.saved_corpse()) again.corpse = *corpse;
    else again.corpse.clear();
    if (lead.companion.hired) again.merc_items = lead.stock_merc_items;
    for (std::size_t index = 0; index < header.difficulty.size(); ++index) {
        auto& byte = header.difficulty[index];
        byte = std::uint8_t((byte & 0x7f) | (int(index) == difficulty ? 0x80 : 0));
    }
    again.header = std::move(header);
    again.panel = d2d::game::panel_stats(*world.game_data, again.header, again.items, again.stats);
    again.fresh = false;
    return again;
}

}  // namespace d2d::autopilot
