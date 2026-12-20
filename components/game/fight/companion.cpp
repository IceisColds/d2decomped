// SPDX-License-Identifier: GPL-3.0-or-later
// Fight (fight.hpp): the Paladin companion's own part of the hireling's turn
// (docs/companions.md). Not in the original game. He is the hero's `merc`
// with companion_unit set: merc_turn follows, walks, strikes and dies for him
// as for a hireling; here are his stats, his skill levels and his attack pick.
#include "fight.hpp"

#include "ai.hpp"
#include "ai/units.hpp"
#include "character.hpp"
#include "gamedata.hpp"
#include "internal.hpp"
#include "log.hpp"

#include <combat.hpp>
#include <companion/companion.hpp>
#include <d2s.hpp>
#include <d2s_items.hpp>
#include <hire.hpp>
#include <merc.hpp>
#include <monsters.hpp>
#include <rules.hpp>
#include <skills.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <utility>

namespace d2d::game {

namespace {

// Hero::merc_ids / merc_levels: what he has ready.
constexpr std::size_t kAttackSlot = 0, kAuraSlot = 1, kShieldSlot = 2;

}  // namespace

auto hireling_env(const Fight::Hero& owner, d2d::rules::Rng* rolls) -> d2d::rules::CalcEnv {
    if (!owner.companion_unit) return { [](int) { return 0; }, [](int) { return 0; }, [](int) { return 0; }, owner.merc_st.level, rolls };
    const auto level_in = [](const auto& levels, int skill) {
        const int index = d2d::rules::companion_skill_index(skill);
        return index >= 0 ? int(levels[std::size_t(index)]) : 0;
    };
    return { [&owner, level_in](int skill) { return level_in(owner.companion.skills, skill); },
             [&owner, level_in](int skill) { return level_in(owner.companion_levels, skill); },
             [](int) { return 0; }, owner.merc_st.level, rolls };
}

// A learned skill takes his gear's +skills, as a player's does.
auto Fight::companion_level_stats() -> void {
        auto& hero = *actor;
        const auto own = d2d::rules::companion_stats(hero.companion.level);
        hero.merc_st = { own.level, own.life, own.defense, own.dmg_min, own.dmg_max, own.attack_rating, own.resist, own.str, own.dex };
        const auto props = gear_props(*game_data, hero.character.merc_items);
        for (int index = 0; index < d2d::rules::kCompanionSkillCount; ++index) {
            const int learned = hero.companion.skills[std::size_t(index)];
            const auto* skill = game_data->skills.get(d2d::rules::companion_skill_id(index));
            const int bonus = learned > 0 && skill ? d2d::rules::item_skill_bonus(*skill, d2d::rules::kPaladinClass, props) : 0;
            hero.companion_levels[std::size_t(index)] = std::uint8_t(std::clamp(learned + bonus, 0, 99));
        }
        hero.merc_ids = {}; hero.merc_levels = {};
        const auto ready = [&](std::size_t slot, int skill) {
            const int index = d2d::rules::companion_skill_index(skill);
            if (index < 0 || hero.companion_levels[std::size_t(index)] == 0) return;
            hero.merc_ids[slot] = skill;
            hero.merc_levels[slot] = hero.companion_levels[std::size_t(index)];
        };
        ready(kAttackSlot, hero.companion.pinned_skill);
        ready(kAuraSlot, hero.companion.pinned_aura);
        ready(kShieldSlot, d2d::rules::kHolyShield);
        if (!hero.merc_levels[kShieldSlot] || !merc_gear().shield) {
            if (hero.merc_buff.skill == d2d::rules::kHolyShield) hero.merc_buff = {};
            if (hero.merc && hero.merc_skill == d2d::rules::kHolyShield) hero.merc->struck = true;
        }
        // His aura runs all the time, as a player's does: no pick of his AI's starts it.
        const int aura = hero.merc_levels[kAuraSlot] > 0 ? hero.merc_ids[kAuraSlot] : -1;
        if (hero.merc_aura != aura) hero.merc_aura_next = 0;
        hero.merc_aura = aura;
        if (hero.companion_npc) {
            hero.companion_npc->player_gfx = game_data->look_of(hero.character.merc_items);
            if (hero.merc) hero.merc->npc.player_gfx = hero.companion_npc->player_gfx;
        }
        if (hero.merc) hero.merc->hit_points = std::min(hero.merc->hit_points, merc_max_life());
    }

// His swing with `skill`: a player's, at his own levels. Holy Shield's damage joins Smite's while it runs.
auto Fight::companion_swing(const d2d::rules::Skill& skill, int lvl) -> d2d::rules::Swing {
        auto swing = skill_swing(skill, lvl, merc_calc_env(), false);
        const auto* shield = game_data->skills.get(actor->merc_buff.skill);
        if (swing.smite && shield) {
            swing.skill_lo = d2d::rules::skill_phys(game_data->skills, *shield, merc_calc_env(), actor->merc_buff.level, false);
            swing.skill_hi = d2d::rules::skill_phys(game_data->skills, *shield, merc_calc_env(), actor->merc_buff.level, true);
        }
        return swing;
    }

// What his attack skill does besides its blow. True: no blow lands (Conversion turned the foe).
auto Fight::companion_skill_hit(std::size_t target, const d2d::rules::Blow& blow, std::uint32_t now_ms) -> bool {
        const auto* skill = game_data->skills.get(actor->merc_skill);
        if (!skill || !blow.hit) return false;
        auto& foe = monsters[target];
        const auto env = merc_calc_env();
        const int lvl = std::max(actor->merc_skill_level, 1);
        if (skill->srvdofunc == ServerDoFunction::kSacrifice) {
            // The life it costs a player; he keeps his last point.
            const int struck = std::min(blow.phys_fine, foe.life_fine());
            const int cost = struck > 0 ? d2d::rules::mul_div(struck, d2d::rules::eval_calc(game_data->skills, skill->calc[1], env, skill->id, lvl), 100) : 0;
            if (cost > 0) actor->merc->set_life_fine(std::max(actor->merc->life_fine() - cost, 256));
            return false;
        }
        if (skill->srvdofunc != ServerDoFunction::kConversion || foe.align != 0 || !swaps_ai(*game_data, foe) || skill->auratarget.empty()) return false;
        if (actor->merc->seed(100) >= d2d::rules::eval_calc(game_data->skills, skill->calc[0], env, skill->id, lvl)) return false;
        const int length = std::max(d2d::rules::eval_calc(game_data->skills, skill->auralen, env, skill->id, lvl), 1);
        foe.states.push_back({ skill->id, lvl, now_ms + std::uint32_t(length) * 40 });
        turn_good(foe, actor->merc_st.level);
        return true;
    }

// Zeal's next hit (kRepeatedHit: calc1 a swing): the swing is cut at its blow and starts anew while a foe stands in
// reach, its own first.
auto Fight::companion_next_hit() -> bool {
        if (actor->companion_hits_left <= 0) return false;
        --actor->companion_hits_left;
        const auto in_reach = [&](const Monster& monster) {
            return monster.alive() && monster.align == 0 && std::hypot(monster.unit.x - actor->merc->unit.x, monster.unit.y - actor->merc->unit.y) <= kMeleeReach;
        };
        if (actor->merc_target >= 0 && in_reach(monsters[std::size_t(actor->merc_target)])) return true;
        const auto next = std::ranges::find_if(monsters, in_reach);
        if (next == monsters.end()) { actor->companion_hits_left = 0; return false; }
        actor->merc_target = int(next - monsters.begin());
        return true;
    }

// Holy Shield first while he holds a shield, then his picked skill from where it reaches, else a run at the foe
// (`run_at`) and a plain swing. Like a hireling he pays no mana.
auto Fight::companion_attack(const d2d::rules::MercFightView& view, const Monster& target, std::uint32_t now_ms, const std::function<bool()>& run_at)
    -> d2d::rules::MercAttack {
        using Kind = d2d::rules::MercAttack::Kind;
        constexpr int kSwingMode = 4, kSequenceMode = 14;                // kMonsterModes: A1, SQ
        constexpr int kHammerReach = 5, kCastReach = 40;                 // subtiles
        const bool shielded = merc_gear().shield != nullptr;
        const auto ready = [&](std::size_t slot) { return view.levels[slot] > 0 ? game_data->skills.get(view.ids[slot]) : nullptr; };
        const auto use = [&](const d2d::rules::Skill& skill) {
            const int mode = monster_mode(skill.anim, kSwingMode);
            actor->companion_hits_left = skill.srvstfunc == ServerStartFunction::kRepeatedHit
                ? std::max(d2d::rules::eval_calc(game_data->skills, skill.calc[0], merc_calc_env(), skill.id, view.levels[kAttackSlot]), 1) - 1 : 0;
            return d2d::rules::MercAttack{ .kind = Kind::skill, .skill = skill.id, .mode = mode == kSequenceMode ? kSwingMode : mode };
        };
        if (const auto* shield = ready(kShieldSlot); shield && shielded && !view.running[kShieldSlot]) return use(*shield);
        const auto* skill = ready(kAttackSlot);
        const bool weak = actor->merc->hit_points * 4 < merc_max_life();
        if (skill && (now_ms < actor->companion_skill_ready || (skill->srvdofunc == ServerDoFunction::kSmite && !shielded)
                      || (skill->srvdofunc == ServerDoFunction::kSacrifice && weak) || self_cast(*skill)))
            skill = nullptr;
        const bool cast = skill && skill->srvdofunc != ServerDoFunction::kAttack && missile_skill(*skill);
        // Holy Bolt only hurts the undead.
        const bool bolt = cast && skill->srvdofunc != ServerDoFunction::kBlessedHammer && skill->srvdofunc != ServerDoFunction::kFistOfTheHeavens;
        if (bolt && (std::size_t(target.type) >= game_data->monsters.types.size() || !game_data->monsters.types[std::size_t(target.type)].undead)) skill = nullptr;
        if (skill && cast && view.gap <= (skill->srvdofunc == ServerDoFunction::kBlessedHammer ? kHammerReach : kCastReach)) {
            const int wait = d2d::rules::eval_calc(game_data->skills, skill->delay, merc_calc_env(), skill->id, view.levels[kAttackSlot]);
            actor->companion_skill_ready = now_ms + std::uint32_t(std::max(wait, 0)) * 40;
            return use(*skill);
        }
        if (view.gap > 2 || !view.melee) {
            if (!run_at()) return { .kind = Kind::failed };
            // ponytail: Charge is a faster run, then its blow; a player's runs as one moving skill.
            if (skill && skill->srvdofunc == ServerDoFunction::kCharge) actor->merc->move_pct = 50;
            return { .kind = Kind::moved };
        }
        return skill && !cast ? use(*skill) : d2d::rules::MercAttack{ .kind = Kind::swing };
    }

// His share of a kill: a hireling's (merc_share), on his own curve, never past the player's level.
auto Fight::companion_share(const Monster& monster, std::uint32_t now_ms) -> void {
        auto& companion = actor->companion;
        const int at_level = companion.level, owner_level = int(actor->character.stats.get(d2d::d2s::kLevel));
        auto award = d2d::rules::kill_award(int(std::min<std::int64_t>(monster.stats.exp, 0x7fffffff)), at_level, monster.stats.level,
                                            int(merc_gear().sum[std::size_t(d2d::d2s::kAddExperience)]),
                                            game_data->exp_ratio, game_data->exp_ratio_shift, game_data->max_level);
        award = std::min<std::int64_t>(award, (d2d::rules::companion_exp_for_level(at_level + 1) - d2d::rules::companion_exp_for_level(at_level)) >> 6);
        const auto total = d2d::rules::merc_kill_exp(companion.exp, award, merc_blow, at_level, owner_level);
        if (d2d::rules::companion_gain_exp(companion, total - companion.exp, owner_level) == 0) return;
        merc_level_stats();
        actor->merc->set_life_fine(merc_max_life() * 256);
        d2d::log::info("{}'s Paladin reaches level {}", actor->character.name, companion.level);
        death_level_skills(d2d::rules::kStatSkillOnLevelUp, true, -1, now_ms, {});
    }

}  // namespace d2d::game
