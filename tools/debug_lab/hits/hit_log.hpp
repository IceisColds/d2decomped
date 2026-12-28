// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <combat.hpp>
#include <d2s.hpp>
#include <fight.hpp>
#include <gamedata.hpp>
#include <level.hpp>
#include <uniques.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace d2d::test::hits {
using Amount = std::int64_t;
using Damage = std::array<Amount, 8>;
using Resists = std::array<int, 6>;
using Hero = game::Fight::Hero;

inline Amount life(const Hero& hero) { return hero.character.stats.get(d2s::kLife); }

inline const char* kind(rules::Boss boss) {
    switch (boss) {
    case rules::Boss::none: return "none";
    case rules::Boss::champion: return "champion";
    case rules::Boss::unique: return "unique";
    case rules::Boss::superunique: return "superunique";
    case rules::Boss::minion: return "minion";
    }
    return "unknown";
}

// Signed post-mitigation fields. Keep the residual explicit for partial
// records, clamps and effects that have no physical or elemental field.
inline Damage split(const rules::StruckBlow& blow) {
    // Soft missile hits can carry an elemental total without a typed part.
    // Their fraction belongs to that total rather than the physical field.
    const auto physical = blow.raw < 0 && blow.physical == 0 && blow.elemental > 0
        ? Amount{0} : rules::physical_now(blow);
    Damage result{ physical, rules::part_fine(blow.parts[4]), rules::part_fine(blow.parts[0]),
                   rules::part_fine(blow.parts[1]), rules::part_fine(blow.parts[2]), 0, blow.life_drain_fine, 0 };
    Amount rest = Amount(blow.damage) * 256 + blow.frac;
    for (auto value : result) rest -= value;
    result.back() = rest;
    return result;
}

struct Log {
    std::ofstream output;
    int tick = 0, game_number = 0;
    Log() {
        const auto* folder = std::getenv("D2D_LAB_DIR");
        if (!folder || !*folder) throw std::runtime_error("Missing D2D_LAB_DIR");
        output.exceptions(std::ios::failbit | std::ios::badbit);
        output.open(std::filesystem::path(folder) / "hits.csv");
        output << "event,game,tick,hero,hero_id,area,difficulty,life,max_life,lost,attacker,type,boss,near15,near6,"
                  "physical,magic,fire,lightning,cold,poison,drain,other,"
                  "hero_physical,hero_magic,hero_fire,hero_lightning,hero_cold,hero_poison,"
                  "enemy_physical,enemy_magic,enemy_fire,enemy_lightning,enemy_cold,enemy_poison\n";
    }

    void row(std::string_view event, const game::Fight& fight, const Hero& hero, const rules::Fighter& stats,
             Amount lost, const Damage& damage = {}, int striker = -1) {
        const int area = fight.level ? fight.level->id : -1;
        int close_count = 0, nearby = 0, type = -1;
        const char* boss = "unknown";
        Resists enemy{};
        bool known = false;
        for (const auto& monster : fight.monsters) {
            if (monster.align == 0 && monster.targetable() && !monster.ally_not_interact(*fight.game_data, area)) {
                const auto distance = std::hypot(monster.unit.x - hero.player.x, monster.unit.y - hero.player.y);
                close_count += distance <= 1.5f;
                nearby += distance <= 6.f;
            }
            if (striker < 0 || monster.id != striker) continue;
            type = monster.type;
            boss = kind(monster.boss);
            // Same resistance fields as the client, including cached aura and curse cuts.
            enemy = monster.target(*fight.game_data).res;
            for (std::size_t index = 0; index < enemy.size(); ++index) enemy[index] += monster.res_cut[index];
            known = true;
        }
        output << event << ',' << game_number << ',' << tick << ",\"";
        for (char letter : hero.character.name) {
            if (letter == '"') output << '"';
            output << letter;
        }
        output << "\"," << hero.id << ',' << area << ',' << int(hero.character.header.active_difficulty())
               << ',' << life(hero) << ',' << hero.character.stats.get(d2s::kMaxLife) << ',' << lost
               << ',' << striker << ',' << type << ',' << boss << ',' << close_count << ',' << nearby;
        for (auto value : damage) output << ',' << value;
        output << ',' << stats.dr_pct << ',' << stats.res_magic;
        for (auto value : stats.res) output << ',' << value;
        for (auto value : enemy) {
            output << ',';
            if (known) output << value;
        }
        output << '\n';
    }

    void leave(const game::Fight& fight, const Hero& hero, std::string_view objective, int frame) {
        tick = frame;
        if (objective == "Chicken") row("exit", fight, hero, hero.player_combat, 0);
        ++game_number;
    }
};

// Only the simulation thread during a measured world.tick can emit records.
inline thread_local Log* active = nullptr;
struct Scope {
    Scope(Log& log, int tick) { log.tick = tick; active = &log; }
    ~Scope() { active = nullptr; }
};

inline void blows(const game::Fight& fight, const Hero& hero, const game::Foe& foe) {
    if (!active) return;
    Amount remainder = Amount(foe.damage) * 256 + foe.frac;
    for (const auto& blow : foe.blows) {
        // Soft hits suppress hit recovery but can still take life.
        if (!blow.landed && !blow.damage && !blow.frac) continue;
        active->row("hit", fight, hero, foe.fighter, 0, split(blow), blow.striker);
        remainder -= Amount(blow.damage) * 256 + blow.frac;
    }
    if (remainder > 0) {
        Damage damage{};
        damage.back() = remainder;
        active->row("unassigned", fight, hero, foe.fighter, 0, damage);
    }
}

inline void loss(const game::Fight& fight, const Hero& hero, Amount before, std::string_view event, std::size_t field) {
    if (!active || life(hero) >= before) return;
    const auto lost = before - life(hero);
    Damage damage{};
    if (event != "loss") damage[field] = lost;
    active->row(event, fight, hero, hero.player_combat, lost, damage);
}
} // namespace d2d::test::hits
