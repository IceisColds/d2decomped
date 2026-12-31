// SPDX-License-Identifier: GPL-3.0-or-later
#include "session.hpp"

#include "autopilot/memories.hpp"
#include "panels/panels.hpp"

#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <level.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace d2d::client {

void ClientSession::finish_party_game() {
    auto& bonds = offline_party.bonds;
    const std::string previous = bonds.active() ? party_meter.damage_leader() : std::string{};
    for (auto& moment : party_meter.finish())
        journey.note(Chapter::moments, moment.hero, std::move(moment.detail));
    if (bonds.active()) {
        auto& memories = offline_party.memories;
        memories.before(bonds);
        bonds.finish(previous, party_meter.damage_leader());
        memories.finish(bonds, offline_party.stories.party_deaths(), living::Memories::today());
    }
}

void ClientSession::open_journey() {
    finish_party_game();  // Before switching the journal to the new leader or difficulty.
    journey.end(Result::interrupted);
    director.reset();
    watching = !net_game && !lan_client && !lan_host;
    battle_step = {};
    boss_index = -1;
    fight.on_incoming = {};
    fight.on_drink = {};
    fight.on_victory = {};
    fight.on_party_hit = {};
    fight.on_raise_time = {};
    fight.on_raised = {};
    if (!watching) return;
    const auto& leader = world.lead().character;
    party_meter.begin(leader.name, int(leader.header.active_difficulty()),
                      cfg_file.empty() ? std::filesystem::path{} : cfg_file.parent_path() / "party-hall.txt");
    journey.open(cfg_file.empty() ? std::filesystem::path{} : cfg_file.parent_path() / "journey.log",
                 { leader.name, leader.character_class, leader.expansion, leader.header.hardcore() },
                 leader.header.active_difficulty(), int(leader.stats.get(d2d::d2s::kLevel)));
    const auto index = std::size_t(std::clamp(int(leader.header.active_difficulty()), 0, 2));
    journey_quests = leader.header.quests[index];
    journey_waypoints = leader.header.waypoints[index];
    journey_dead = fight.dead();
    journey_loot = loot_log.rows().size();
    offline_party.stories.restart(journey.count(Chapter::all));
    fight.on_party_hit = [this](int id, d2d::game::HitSource source, int loss, int victim) {
        if (offline_party.bonds.active() && source != d2d::game::HitSource::unknown)
            offline_party.bonds.hit(id, loss, victim == battle_step.id ? victim : -1);
        if (const auto* owner = fight.hero_of(id)) {
            party_meter.hit(owner->character.name, source, loss);
            auto& voice = loot_log.recap.commentary;
            if (voice.enabled() && source == d2d::game::HitSource::player) voice.battle.hit(owner->character.name, loss);
        } else party_meter.unknown(loss);
    };
    fight.on_raised = [this](int fallen) {
        const int helper = offline_party.bonds.revived(fallen);
        if (helper >= 0) {
            offline_party.stories.rescue(helper, fallen);
            offline_party.memories.revive(helper, fallen, living::Memories::today());
        }
    };
    fight.on_raise_time = [this](int id, float seconds, int fallen) {
        offline_party.bonds.channel(id, fallen);
        if (const auto* helper = fight.hero_of(id)) party_meter.totals(helper->character.name).raising += seconds;
    };
    fight.on_incoming = [this](int id, std::int64_t damage) {
        if (const auto* target = fight.hero_of(id); target && damage > 0) party_meter.totals(target->character.name).incoming += damage;
        if (battle_step.id >= 0 && id == world.lead().id && damage > 0) battle_step.incoming += damage;
    };
    fight.on_drink = [this](int id) {
        if (const auto* drinker = fight.hero_of(id)) ++party_meter.totals(drinker->character.name).potions;
        if (battle_step.id >= 0 && id == world.lead().id) ++battle_step.potions;
    };
    fight.on_victory = [this](const Monster& victim) {
        if (fight.actor) {
            ++party_meter.totals(fight.actor->character.name).kills;
            if (offline_party.bonds.active() && battle_step.id >= 0 && victim.id == battle_step.id) {
                offline_party.stories.victory(fight.actor->id);
                std::vector<living::Witness> present;
                for (const auto& member : world.players) {
                    if (!world.here(*member) || member->out || member->ghost || member->body
                        || member->pmode == d2d::game::kModeDT || member->pmode == d2d::game::kModeDD) continue;
                    const auto& stats = member->character.stats;
                    present.push_back({ member->character.name, int(stats.get(d2d::d2s::kLevel)),
                                        stats.fixed(d2d::d2s::kLife) > 0 });
                }
                offline_party.memories.win(battle_step.boss, present, living::Memories::today());
            }
            offline_party.bonds.kill(fight.actor->id, victim.id == battle_step.id ? victim.id : -1);
            auto& voice = loot_log.recap.commentary;
            if (voice.enabled()) voice.battle.kill(fight.actor->id, fight.actor->character.name);
        }
        if (battle_step.id >= 0 && victim.id == battle_step.id) battle_step.credited = true;
    };
}

void ClientSession::begin_battle_step() {
    party_meter.step();
    auto& bonds = offline_party.bonds;
    if (!coop.empty() || net_game || lan_host || lan_client || world.split_levels) bonds.cancel();
    else if (offline_party.available) {
        const auto& lead = world.lead();
        if (!bonds.active()) {
            bonds.start(cfg_file.empty() ? std::filesystem::path{} : cfg_file.parent_path() / "party-relationships.txt",
                        lead.character.name, lead.character.header.hardcore());
            offline_party.memories.start(cfg_file.empty() ? std::filesystem::path{} : cfg_file.parent_path() / "party-memories.txt",
                                         lead.character.name, lead.character.header.hardcore(), party_meter.difficulty());
        }
        bonds.tick();
        offline_party.memories.begin();
        auto& stories = offline_party.stories;
        stories.begin(world_ms + d2d::game::kTickMs);
        if (offline_party.enabled) {
            for (const auto& member : world.players) {
                if (member.get() != &lead && (!member->offline_follower || !world.here(*member))) continue;
                bonds.bind(member->id, member->character.name);
                stories.bind(member->id, member->character.name);
                offline_party.memories.bind(member->id, member->character.name);
            }
        }
    } else bonds.cancel();
    if (!bonds.active()) offline_party.memories.cancel();
    auto& voice = loot_log.recap.commentary;
    if (voice.enabled()) {
        const bool field = driving_autopilot() && world.level && !d2d::game::in_town(world.level) && !fight.dead();
        voice.battle.begin(field ? world.level->id : 0, loot_log.statistics.session().active_ms);
    }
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

void ClientSession::note_progress() {
    if (!world.level || !world.game_data) return;
    const auto& leader = world.lead().character;
    const auto& header = leader.header;
    const auto& data = *world.game_data;
    const int difficulty = header.active_difficulty();
    if (difficulty < 0 || difficulty > 2) return;
    const auto index = std::size_t(difficulty);
    const auto& area = world.level->name;
    journey.visit(world.level->id, area, int(leader.stats.get(d2d::d2s::kLevel)));
    if (journey_quests != header.quests[index]) {
        for (const auto& quest : kQuestLog) {
            if (!header.quest_flag(difficulty, quest.quest, 0) || (journey_quests[std::size_t(quest.quest) * 2] & 1)) continue;
            const auto name = d2d::game::string_id(data, std::uint16_t(quest.name));
            journey.note(Chapter::progress, area, std::format("Quest reward: {}", name));
        }
        journey_quests = header.quests[index];
    }
    if (journey_waypoints != header.waypoints[index]) {
        for (const auto& act : data.waypoint_levels) {
            for (const auto& point : act) {
                if (header.waypoint(difficulty, point.waypoint)
                    && !(journey_waypoints[std::size_t(point.waypoint / 8)] & (1 << (point.waypoint % 8))))
                    journey.note(Chapter::progress, point.name, "Waypoint unlocked");
            }
        }
        journey_waypoints = header.waypoints[index];
    }
    const auto rows = loot_log.rows();
    while (journey_loot < rows.size()) {
        const auto& item = rows[journey_loot++];
        auto& voice = loot_log.recap.commentary;
        if (voice.enabled() && item.high_rune && !item.target.empty()) voice.battle.rune(item.finder, item.name);
        using autopilot_ui::LootKind;
        if (item.kind != LootKind::unique && item.kind != LootKind::set && !item.high_rune) continue;
        if (offline_party.bonds.active()) {
            const int rank = item.high_rune ? item.rune_number : item.kind == LootKind::unique ? 2 : 1;
            offline_party.memories.find(item.finder, rank, item.name, item.area, living::Memories::today());
            using living::Reaction;
            offline_party.stories.found(item.finder, item.high_rune ? Reaction::rune
                                         : item.kind == LootKind::set ? Reaction::set : Reaction::unique);
        }
        const auto kind = item.high_rune ? "Rune" : item.kind == LootKind::set ? "Set" : "Unique";
        journey.note(Chapter::finds, item.area, std::format("{} / {} found {}", kind, item.finder, item.name));
    }
}

void ClientSession::finish_battle_step() {
    auto& step = battle_step;
    step.dead = fight.dead() || world.lead().ghost || world.lead().body.has_value();
    auto& bonds = offline_party.bonds;
    if (bonds.active()) {
        if (world.level && !d2d::game::in_town(world.level)) {
            for (const auto& member : world.players) {
                if (!world.here(*member) || member->ghost || member->body || member->out
                    || member->pmode == d2d::game::kModeDT || member->pmode == d2d::game::kModeDD) continue;
                const auto& stats = member->character.stats;
                bonds.life(member->id, world.level->id, stats.fixed(d2d::d2s::kLife), stats.fixed(d2d::d2s::kMaxLife));
            }
        }
        bonds.end_tick();
        if (world.level && offline_party.enabled) {
            const bool town = d2d::game::in_town(world.level);
            auto& stories = offline_party.stories;
            for (const auto& member : world.players) {
                if (!world.here(*member) || member->out) continue;
                const bool dead = member->ghost || member->body || member->pmode == d2d::game::kModeDT
                    || member->pmode == d2d::game::kModeDD || (member.get() == &world.lead() && step.dead);
                const auto& stats = member->character.stats;
                stories.status(member->id, dead, stats.fixed(d2d::d2s::kLife), stats.fixed(d2d::d2s::kMaxLife), !town,
                               &offline_party.memories, world.level->name);
            }
            stories.finish(town, party_meter.game_leader());
        }
    }
    const auto first_drop = journey_loot;
    note_progress();
    if (director.enabled) direct_battle(first_drop);
    if (step.dead || !world.level || d2d::game::in_town(world.level)) journey.survival(0, {}, 0, 0);
    else {
        const auto& stats = world.lead().character.stats;
        journey.survival(world.level->id, world.level->name, stats.fixed(d2d::d2s::kLife), stats.fixed(d2d::d2s::kMaxLife));
    }
    auto& voice = loot_log.recap.commentary;
    if (voice.enabled() && driving_autopilot()) {
        const auto now = loot_log.statistics.session().active_ms;
        const bool field = !step.dead && world.level && !d2d::game::in_town(world.level);
        voice.battle.begin(field ? world.level->id : 0, now);
        if (field) {
            for (const auto& member : world.players) {
                if (!member->offline_follower) continue;   // Inspector already covers the leader.
                const auto& stats = member->character.stats;
                const bool alive = world.here(*member) && !member->ghost && !member->body && !member->out;
                voice.battle.life(member->id, member->character.name, alive ? stats.fixed(d2d::d2s::kLife) : 0,
                                  stats.fixed(d2d::d2s::kMaxLife));
            }
            voice.report_battle(now);
        }
    }
    const auto attempts = journey.count(Chapter::bosses);
    if (step.id >= 0 && !step.credited && (!world.level || world.level->id != kActBosses[std::size_t(step.boss)].area)) {
        journey.end(step.dead ? Result::death : Result::retreat);
        step.id = -1;
    } else if (step.id >= 0 && !step.credited) {
        const auto& list = fight.monsters;
        if (std::size_t(boss_index) >= list.size() || list[std::size_t(boss_index)].id != step.id)
            boss_index = fight.monster_index(step.id);
        step.missing = boss_index < 0 || fight.mon_level != world.level || list[std::size_t(boss_index)].gone;
        if (!step.missing) step.after = list[std::size_t(boss_index)].life_fine();
    }
    journey.tick(step, int(d2d::game::kTickMs));
    // Being in the arena is not itself an attempt. Record a death even if the
    // boss wasn't engaged, or if the team landed the killing blow this tick.
    if (step.dead && !journey_dead && world.level &&
        (attempts == journey.count(Chapter::bosses) || journey.entry(Chapter::bosses, 0).battle.result != Result::death))
        journey.note(Chapter::setbacks, world.level->name, "Death");
    journey_dead = step.dead;
}

// Read only after world.tick. Never move an actor or switch the input owner.
void ClientSession::direct_battle(std::size_t first_drop) {
    if (!driving_autopilot() || !coop.empty() || battle_step.dead || !world.level || d2d::game::in_town(world.level)
        || fight.mon_level != world.level || !focus_free() || autopilot_hud.open() || pad_playing) {
        director.reset();
        return;
    }
    director.begin(world.level->id);
    const auto& leader = world.lead().player;
    const auto relative = [&](const auto& unit) -> Director::Offset { return { unit.x - leader.x, unit.y - leader.y }; };
    const auto drops = loot_log.rows();
    for (const auto& person : world.players) {
        if (!world.here(*person) || person->ghost || person->body || person->out) continue;
        const auto& stats = person->character.stats;
        const auto life = stats.fixed(d2d::d2s::kLife);
        const auto maximum = stats.fixed(d2d::d2s::kMaxLife);
        if (life <= 0 || maximum <= 0) continue;
        bool found = false;
        for (auto i = first_drop; i < drops.size(); ++i)
            if (drops[i].high_rune && drops[i].finder == person->character.name) found = true;
        int nearby = 0;
        if (person->offline_follower) {
            for (const auto& enemy : fight.monsters) {
                if (!enemy.alive() || enemy.align != 0) continue;
                const float dx = enemy.unit.x - person->player.x, dy = enemy.unit.y - person->player.y;
                if (dx * dx + dy * dy <= 2.25f && ++nearby == 3) break;
            }
        }
        director.hero(person->id, relative(person->player), life <= maximum / 4, nearby >= 3, person->raising >= 0, found);
    }
    if (battle_step.id >= 0 && boss_index >= 0 && std::size_t(boss_index) < fight.monsters.size()) {
        const auto& enemy = fight.monsters[std::size_t(boss_index)];
        if (enemy.id == battle_step.id && enemy.alive()) director.boss(relative(enemy.unit));
    }
    director.finish();
}

}  // namespace d2d::client
