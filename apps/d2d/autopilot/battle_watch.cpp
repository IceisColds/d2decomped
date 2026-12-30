// SPDX-License-Identifier: GPL-3.0-or-later
#include "session.hpp"

#include <d2s_items.hpp>
#include <level.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>

namespace d2d::client {

void ClientSession::open_journey() {
    journey.end(Result::interrupted);
    watching = !net_game && !lan_client && !lan_host;
    battle_step = {};
    boss_index = -1;
    fight.on_incoming = {};
    fight.on_drink = {};
    fight.on_victory = {};
    if (!watching) return;
    const auto& leader = world.lead().character;
    journey.open(cfg_file.empty() ? std::filesystem::path{} : cfg_file.parent_path() / "journey.log",
                 { leader.name, leader.character_class, leader.expansion, leader.header.hardcore() },
                 leader.header.active_difficulty(), int(leader.stats.get(d2d::d2s::kLevel)));
    fight.on_incoming = [this](int id, std::int64_t damage) {
        if (battle_step.id >= 0 && id == world.lead().id && damage > 0) battle_step.incoming += damage;
    };
    fight.on_drink = [this](int id) {
        if (battle_step.id >= 0 && id == world.lead().id) ++battle_step.potions;
    };
    fight.on_victory = [this](const Monster& victim) {
        if (battle_step.id >= 0 && victim.id == battle_step.id) battle_step.credited = true;
    };
}

void ClientSession::begin_battle_step() {
    battle_step = {};
    if (!world.level || world.level != fight.mon_level || !world.game_data || fight.dead()) return;
    const auto arena = std::ranges::find(kActBosses, world.level->id, &ActBoss::area);
    if (arena == kActBosses.end()) return;
    battle_step.boss = int(arena - kActBosses.begin());
    const auto& rows = world.game_data->mon_bin;
    const auto bin = std::size_t(arena->monster);
    const int type = bin < rows.size() ? int(rows[bin]) : arena->monster;
    const auto matches = [type](const Monster& enemy) {
        return enemy.type == type && enemy.alive() && enemy.align == 0;
    };
    const auto& list = fight.monsters;
    if (boss_index < 0 || std::size_t(boss_index) >= list.size() || !matches(list[std::size_t(boss_index)])) {
        const auto found = std::ranges::find_if(list, matches);
        if (found == list.end()) return;
        boss_index = int(found - list.begin());
    }
    const auto& enemy = list[std::size_t(boss_index)];
    battle_step.id = enemy.id;
    battle_step.before = enemy.life_fine();
    battle_step.maximum = enemy.max_life_fine();
}

void ClientSession::finish_battle_step() {
    auto& step = battle_step;
    step.dead = fight.dead() || world.lead().ghost || world.lead().body.has_value();
    if (step.id >= 0 && !step.credited) {
        if (!world.level || world.level->id != kActBosses[std::size_t(step.boss)].area) {
            journey.end(step.dead ? Result::death : Result::retreat);
            return;
        }
        const auto& list = fight.monsters;
        if (std::size_t(boss_index) >= list.size() || list[std::size_t(boss_index)].id != step.id)
            boss_index = fight.monster_index(step.id);
        step.missing = boss_index < 0 || fight.mon_level != world.level || list[std::size_t(boss_index)].gone;
        if (!step.missing) step.after = list[std::size_t(boss_index)].life_fine();
    }
    journey.tick(step, int(d2d::game::kTickMs));
}

}  // namespace d2d::client
