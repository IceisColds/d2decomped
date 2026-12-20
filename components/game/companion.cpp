// SPDX-License-Identifier: GPL-3.0-or-later
// World-side Paladin companion (companion.hpp).
#include "companion.hpp"

#include "ai/units.hpp"
#include "character.hpp"
#include "fight.hpp"
#include "gamedata.hpp"
#include "level.hpp"
#include "log.hpp"
#include "loot.hpp"
#include "npc.hpp"

#include <companion/companion.hpp>
#include <d2s.hpp>
#include <d2s_items.hpp>
#include <hire.hpp>
#include <monsters.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace d2d::game {

const Npc& companion_npc() {
    static Npc npc = [] {
        Npc made;
        made.root = "chars";
        made.code = "PA";
        made.id = "paladin";
        made.name = "Paladin";
        made.velocity = 6;
        made.size_x = 2;
        made.size_y = 2;
        return made;
    }();
    return npc;
}

namespace {

void sync_merc_stats(World& world) {
    auto& hero = *world.actor;
    const auto stats = d2d::rules::companion_stats(hero.companion);
    hero.merc_st.level = stats.level;
    hero.merc_st.life = stats.life;
    hero.merc_st.str = stats.str;
    hero.merc_st.dex = stats.dex;
    hero.merc_st.dmg_min = stats.dmg_min;
    hero.merc_st.dmg_max = stats.dmg_max;
    hero.merc_st.def = stats.defense;
    hero.merc_st.attack_rating = stats.attack_rating;
    hero.character.merc_items.clear();
    for (const auto& item : hero.companion.items)
        if (item.location == d2d::d2s::item_location::kEquipped) hero.character.merc_items.push_back(item);
}

}  // namespace

void companion_load(World& world) {
    auto& hero = *world.actor;
    hero.companion = {};
    if (!world.paladin_companion || !world.characters) return;
    if (auto loaded = d2d::rules::companion_load_file(d2d::rules::companion_path(world.characters->dir, hero.character.name)))
        hero.companion = std::move(*loaded);
}

void companion_store(World& world) {
    if (!world.paladin_companion || !world.characters || world.actor->character.name.empty()) return;
    if (!world.actor->companion.hired) return;
    if (world.actor->merc && world.actor->companion_unit) {
        world.actor->companion.life = std::max(world.actor->merc->hit_points, 0);
        world.actor->companion.dead = world.actor->merc->hit_points <= 0 || world.actor->companion.dead;
    }
    const auto path = d2d::rules::companion_path(world.characters->dir, world.actor->character.name);
    if (!d2d::rules::companion_save_file(path, world.actor->companion))
        d2d::log::warn("companion: could not write {}", path.string());
}

void companion_spawn(World& world) {
    auto& hero = *world.actor;
    hero.companion_unit = false;
    if (!world.paladin_companion || !hero.companion.hired || hero.companion.dead) return;
    hero.merc = Monster{};
    hero.merc->npc = companion_npc();
    hero.merc->unit.shape = hero.merc->npc.shape;
    hero.merc->difficulty = hero.character.header.active_difficulty();
    if (world.level) std::tie(hero.merc->unit.x, hero.merc->unit.y) = world.level->nearest_free(hero.player.x + 1, hero.player.y + 1);
    else { hero.merc->unit.x = hero.player.x + 1; hero.merc->unit.y = hero.player.y + 1; }
    hero.merc_npc = &companion_npc();
    hero.merc_listed = ++hero.list_serial;
    hero.companion_unit = true;
    sync_merc_stats(world);
    hero.merc->id = world.fight.spawning.next_monster_id++;
    hero.merc->hit_points = std::max(hero.companion.life, 1);
    hero.merc->stats.hit_points = hero.companion.max_life;
    hero.merc->mode = "NU";
    hero.merc->next_act = 0;
    hero.merc_aura = hero.companion.pinned_aura;
}

void companion_turn(World& world, std::uint32_t now_ms) {
    auto& hero = *world.actor;
    if (!hero.companion_unit || !hero.merc) return;
    auto& unit = hero.merc->unit;
    if (hero.merc->hit_points <= 0) {
        hero.merc->mode = "DT";
        hero.companion.dead = true;
        hero.companion.life = 0;
        hero.merc.reset();
        hero.companion_unit = false;
        d2d::log::info("the Paladin companion died");
        return;
    }
    hero.companion.life = hero.merc->hit_points;
    const float gap = std::hypot(unit.x - hero.player.x, unit.y - hero.player.y);
    if (gap > float(d2d::rules::kCompanionFollowFar)) {
        if (world.level) std::tie(unit.x, unit.y) = world.level->nearest_free(hero.player.x + 1, hero.player.y + 1);
        else { unit.x = hero.player.x + 1; unit.y = hero.player.y + 1; }
        hero.merc->mode = "NU";
        unit.walking = false;
    } else if (gap > 1.5f) {
        const float step = 0.35f;
        unit.x += (hero.player.x - unit.x) / gap * step;
        unit.y += (hero.player.y - unit.y) / gap * step;
        unit.dir = 0;
        hero.merc->mode = gap > 4.f ? "RN" : "WL";
        unit.walking = true;
        unit.mode_ms = now_ms;
    } else {
        hero.merc->mode = "NU";
        unit.walking = false;
    }

    // Nearby ground items: gold to the player, gear onto the Paladin.
    if (world.loot.ground_level == world.level) {
        for (std::size_t i = world.loot.ground.size(); i-- > 0;) {
            auto& lying = world.loot.ground[i];
            if (std::hypot(lying.x - unit.x, lying.y - unit.y) > float(d2d::rules::kCompanionPickupReach)) continue;
            if (lying.gold > 0) {
                hero.character.stats.values[d2d::d2s::kGold] += lying.gold;
                world.loot.ground.erase(world.loot.ground.begin() + std::ptrdiff_t(i));
                continue;
            }
            if (d2d::rules::companion_pickup(hero.companion, lying.item, world.game_data->rules)) {
                world.loot.ground.erase(world.loot.ground.begin() + std::ptrdiff_t(i));
                sync_merc_stats(world);
            }
        }
    }

    // Combat: nearest live monster in reach, using the pinned skill's level as extra damage.
    Monster* foe = nullptr;
    float best = float(d2d::rules::kCompanionMeleeReach) + 4.f;
    for (auto& monster : world.fight.monsters) {
        if (!monster.alive() || monster.npc.town_ai != d2d::game::TownAi::none) continue;
        const float distance = std::hypot(monster.unit.x - unit.x, monster.unit.y - unit.y);
        if (distance < best) { best = distance; foe = &monster; }
    }
    if (!foe) {
        hero.merc_aura = hero.companion.pinned_aura;
        return;
    }
    if (best > float(d2d::rules::kCompanionMeleeReach)) {
        const float step = 0.4f;
        unit.x += (foe->unit.x - unit.x) / best * step;
        unit.y += (foe->unit.y - unit.y) / best * step;
        hero.merc->mode = "RN";
        unit.walking = true;
        return;
    }
    const auto stats = d2d::rules::companion_stats(hero.companion);
    int damage = stats.dmg_min + int(world.rng.next() % std::uint32_t(std::max(stats.dmg_max - stats.dmg_min, 1) + 1));
    for (const auto& item : hero.companion.items) {
        if (item.location != d2d::d2s::item_location::kEquipped) continue;
        if (item.slot == d2d::d2s::body_location::kRightArm) damage += 3 + item.ilvl / 4;
        if (item.slot == d2d::d2s::body_location::kTorso) hero.merc_st.def += 1;
    }
    int skill_level = 0;
    if (hero.companion.pinned_skill >= 0)
        for (int index = 0; index < d2d::rules::kCompanionSkillCount; ++index)
            if (d2d::rules::companion_skill_id(world.game_data->rules, index) == hero.companion.pinned_skill)
                skill_level = hero.companion.skills[std::size_t(index)];
    damage += skill_level * 2;
    if (hero.companion.pinned_aura >= 0) {
        int aura_level = 0;
        for (int index = 0; index < d2d::rules::kCompanionSkillCount; ++index)
            if (d2d::rules::companion_skill_id(world.game_data->rules, index) == hero.companion.pinned_aura)
                aura_level = hero.companion.skills[std::size_t(index)];
        damage += aura_level;
        hero.merc_aura = hero.companion.pinned_aura;
        hero.merc_skill = hero.companion.pinned_skill;
        hero.merc_skill_level = std::max(skill_level, 1);
    }
    foe->hit_points -= std::max(damage, 1);
    hero.merc->mode = "A1";
    unit.walking = false;
    unit.mode_ms = now_ms;
    if (foe->hit_points <= 0) {
        foe->hit_points = 0;
        foe->mode = "DT";
        d2d::rules::companion_gain_exp(hero.companion, 25u + std::uint32_t(std::max(foe->stats.hit_points, 1) / 4));
        sync_merc_stats(world);
        hero.merc->hit_points = std::min(hero.merc->hit_points + 2, hero.companion.max_life);
        hero.companion.life = hero.merc->hit_points;
    }
}

bool companion_hire(World& world) {
    auto& hero = *world.actor;
    if (!world.paladin_companion) return false;
    if (hero.character.header.merc_seed && !hero.character.header.merc_dead) return false;
    const int level = int(hero.character.stats.get(d2d::d2s::kLevel));
    if (!d2d::rules::hire_companion(hero.companion, std::max(level, 1))) return false;
    companion_spawn(world);
    d2d::log::info("hired the Paladin companion");
    return true;
}

bool companion_resurrect(World& world, int npc) {
    auto& hero = *world.actor;
    if (!world.paladin_companion || !hero.companion.hired || !hero.companion.dead) return false;
    if (!world.level || std::size_t(npc) >= world.level->npcs.size()) return false;
    if (std::ranges::find(d2d::rules::kMercNpcs, world.level->npcs[std::size_t(npc)].hc_idx) == d2d::rules::kMercNpcs.end()) return false;
    const int cost = d2d::rules::companion_resurrect_cost(hero.companion.level);
    auto& gold = hero.character.stats.values[d2d::d2s::kGold];
    auto& bank = hero.character.stats.values[d2d::d2s::kGoldBank];
    if (gold + bank < cost) return false;
    const auto from_purse = std::min<std::int64_t>(gold, cost);
    gold -= from_purse;
    bank -= cost - from_purse;
    if (!d2d::rules::resurrect_companion(hero.companion)) return false;
    companion_spawn(world);
    d2d::log::info("the Paladin companion is back");
    return true;
}

bool companion_merc_item(World& world, int slot) {
    auto& hero = *world.actor;
    if (!hero.companion.hired || hero.companion.dead) return false;
    if (!hero.held && slot >= 1 && slot <= 10) {
        if (auto taken = d2d::rules::companion_take_slot(hero.companion, slot)) {
            hero.held = std::move(*taken);
            sync_merc_stats(world);
        }
        return true;
    }
    if (!hero.held) return true;
    auto given = std::move(*hero.held);
    hero.held.reset();
    hero.held = d2d::rules::companion_give(hero.companion, std::move(given), world.game_data->rules, slot == 0 ? 0 : slot);
    if (hero.held && hero.held->location != d2d::d2s::item_location::kCursor && !hero.held->code.empty()) {
        // companion_give returns the leftover held item (swap or refusal).
    }
    sync_merc_stats(world);
    return true;
}

bool companion_command(World& world, const Command& command) {
    auto& hero = *world.actor;
    if (const auto* skill = std::get_if<cmd::CompanionSkill>(&command)) {
        d2d::rules::companion_learn(world.game_data->rules, hero.companion, skill->skill);
        return true;
    }
    if (const auto* pin = std::get_if<cmd::CompanionPin>(&command)) {
        d2d::rules::companion_pin(world.game_data->rules, hero.companion, pin->skill, pin->aura);
        hero.merc_aura = hero.companion.pinned_aura;
        return true;
    }
    if (const auto* bag = std::get_if<cmd::CompanionBag>(&command)) {
        if (!hero.held) {
            if (auto taken = d2d::rules::companion_take_cell(hero.companion, bag->column, bag->row)) hero.held = std::move(*taken);
            return true;
        }
        auto given = std::move(*hero.held);
        hero.held.reset();
        int column = bag->column, row = bag->row;
        if (column < 0 || row < 0) {
            hero.held = d2d::rules::companion_give(hero.companion, std::move(given), world.game_data->rules, 0);
        } else {
            given.location = d2d::d2s::item_location::kStored;
            given.panel = d2d::d2s::item_panel::kInventory;
            given.column = column;
            given.row = row;
            if (auto occupying = d2d::rules::companion_take_cell(hero.companion, column, row)) hero.held = std::move(*occupying);
            hero.companion.items.push_back(std::move(given));
        }
        sync_merc_stats(world);
        return true;
    }
    return false;
}

}  // namespace d2d::game
