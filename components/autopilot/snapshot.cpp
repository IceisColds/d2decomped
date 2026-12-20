// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot.hpp"

#include <d2s_items.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <uniques.hpp>

#include <algorithm>
#include <cmath>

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

Snapshot snapshot_from(const d2d::game::World& world) {
    Snapshot snap;
    snap.game_data = world.game_data;
    if (!world.level || world.players.empty()) return snap;
    const auto& lead = world.lead();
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
    snap.merc_hired = lead.character.header.merc_seed != 0;
    snap.merc_dead = lead.character.header.merc_dead;
    snap.merc_alive = lead.merc.has_value() && lead.merc->hit_points > 0;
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
    snap.left_skill = int(lead.character.header.left_skill);
    snap.right_skill = int(lead.character.header.right_skill);
    if (world.game_data) {
        if (const auto found = world.game_data->skills.by_name.find("Identify"); found != world.game_data->skills.by_name.end())
            snap.identify_skill = found->second;
        if (const auto found = world.game_data->skills.by_name.find("Town Portal"); found != world.game_data->skills.by_name.end())
            snap.town_portal_skill = found->second;
    }
    for (const auto& monster : world.fight.monsters) {
        if (monster.hit_points <= 0) continue;
        snap.monsters.push_back({ monster.id, monster.type, monster.hit_points, monster.align,
                                  float(monster.unit.x), float(monster.unit.y),
                                  monster.boss != d2d::rules::Boss::none });
    }
    for (std::size_t index = 0; index < world.level->npcs.size(); ++index) {
        const auto& npc = world.level->npcs[index];
        float npc_x = npc.x, npc_y = npc.y;
        if (index < world.npc_states.size()) {
            npc_x = float(world.npc_states[index].x);
            npc_y = float(world.npc_states[index].y);
        }
        snap.npcs.push_back({ int(index), npc.hc_idx, npc.object_id, npc.operate_fn, npc_x, npc_y, npc.door });
    }
    for (const auto& warp : world.level->warps)
        snap.warps.push_back({ warp.unit_x, warp.unit_y, warp.destination });
    for (const auto& ground : world.loot.ground)
        snap.ground.push_back({ ground.id, ground.gold, ground.item.quality, ground.x, ground.y,
                                ground.item.code, ground.item.identified, ground.item.socketed });
    for (const auto& item : lead.character.items)
        snap.items.push_back({ item.id, item.quality, item.location, item.slot, item.panel, item.sockets,
                               item.durability, item.max_durability, item.ilvl, item.code,
                               item.identified, item.socketed, item.ethereal, item.runeword });
    if (snap.store_open) {
        for (const auto& tab : lead.store.tabs)
            for (const auto& good : tab)
                snap.store.push_back({ good.id, good.code });
    }
    return snap;
}

}  // namespace d2d::autopilot
