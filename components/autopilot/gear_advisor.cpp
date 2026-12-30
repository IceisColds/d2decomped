// SPDX-License-Identifier: GPL-3.0-or-later
#include "gear_advisor.hpp"

#include "gear.hpp"
#include "party_gear.hpp"

#include <combat.hpp>
#include <hand_pick.hpp>
#include <inventory.hpp>
#include <item_text.hpp>
#include <merc.hpp>
#include <wear.hpp>

#include <algorithm>
#include <format>
#include <utility>

namespace d2d::autopilot {

float timing_gain(const GearReading& before, const GearReading& after, bool caster) {
    float gain = 0;
    for (std::size_t i = 0; i < 3; ++i) {
        if (!before.ticks[i] || !after.ticks[i]) continue;
        const int weight = i == 1 ? 5 : (i == 0) == caster ? 12 : 1;
        gain += float(weight * (before.ticks[i] - after.ticks[i]));
    }
    return gain;
}

namespace {
using game::World;
using Hero = World::Player;
using d2s::Item;
using Items = std::vector<Item>;
namespace body = d2s::body_location;
namespace place = d2s::item_location;
namespace grid = d2s::item_panel;

const Item* worn(const Items& items, int slot) {
    for (const auto& item : items)
        if (item.location == place::kEquipped && item.slot == slot) return &item;
    return nullptr;
}

std::string label(const World& world, const Item* item) {
    if (!item) return "Empty";
    auto text = game::item_label(*world.game_data, *item, world.lead().character.header.active_difficulty()).text;
    text.erase(0, text.find_first_not_of(' '));
    return text.empty() ? item->code : text;
}

void measure(const World& world, const Hero& hero, const Items& items, GearReading& out) {
    const auto& data = *world.game_data;
    const auto& own = hero.character;
    const int cls = own.header.cls;
    const auto& gfx = own.appearance ? *own.appearance : data.starting_gear[std::size_t(cls)];
    // Her traps' animation, the attack's speed, in place of a swing's (Fight::mode_of_cast).
    const int swing = lays_traps(world, hero) ? game::kModeS2 : game::kModeA1;
    int speed = 0, start = rules::attack_start_frame(cls, {});
    for (int slot : { body::kRightArm, body::kLeftArm }) {
        const auto* item = worn(items, slot);
        if (!item || !game::gear_active(*item)) continue;
        const auto* info = rules::info_of(data.rules, *item);
        const auto base = data.rules.item_base.find(item->code);
        if (!info || info->kind != 2 || base == data.rules.item_base.end()) continue;
        const auto& weapon = base->second;
        int enhanced = 0;
        const auto add = [&](const auto& props) {
            for (const auto& prop : props)
                if (prop.stat == d2s::kMaxDamagePercent) enhanced += prop.value;
        };
        add(item->props);
        for (const auto& filler : item->socketed_items) add(rules::socket_props(data.rules, *item, filler));
        out.damage = int(float(weapon.mindam + weapon.maxdam) * 0.5f * (1.f + float(enhanced) / 100.f) * (item->ethereal ? 1.5f : 1.f));
        speed = base->second.speed;
        start = rules::attack_start_frame(cls, base->second.wclass);
        break;
    }
    for (int mode : { game::kModeSC, game::kModeGH, swing }) {
        const auto& anim = data.composite_timing(cls, mode, gfx, rules::unit_weapon_class(data.rules, items, cls, mode));
        if (!anim.frames) continue;
        const int rate = anim.speed ? int(anim.speed) : 256;
        if (mode == game::kModeSC) out.ticks[0] = rules::cast_ticks(int(anim.frames), rate, out.speed[0]);
        if (mode == game::kModeGH) out.ticks[1] = rules::get_hit_ticks(int(anim.frames), rate, out.speed[1]);
        if (mode == swing) out.ticks[2] = rules::attack_ticks(int(anim.frames), rate, out.speed[2], speed, 0, mode == game::kModeA1 ? start : 0);
    }
}

GearReading read_gear(const World& world, const Hero& hero, const Items& items, const d2s::Stats& stats) {
    GearReading out;
    const auto& data = *world.game_data;
    const auto& header = hero.character.header;
    const auto panel = game::panel_stats(data, header, items, stats);
    const auto life = stats.get(d2s::kMaxLife) - hero.item_max[0] - hero.bo_life;
    const auto scaled = (life + panel.max_flat[0] * 256) * panel.max_percent[0] / 100;
    out.life = int(((life + scaled + panel.per_level_max[0]) >> 8) + panel.bonus[d2s::kMaxLife]);
    out.defense = int(panel.defense);
    for (const auto& item : items) {
        if (!game::gear_active(item)) continue;
        out.score += gear_score(world, hero, item);
        for (const auto& prop : game::set_bonus_props(data, items, item))
            out.score += advisory_property(world, hero, prop);
    }
    for (const auto& prop : game::set_props(data, items)) out.score += advisory_property(world, hero, prop);
    constexpr int res[] = { d2s::kFireResist, d2s::kColdResist, d2s::kLightningResist, d2s::kPoisonResist };
    for (const auto& prop : game::gear_props(data, items)) {
        if (prop.stat == d2s::kFasterCastRate) out.speed[0] += prop.value;
        if (prop.stat == d2s::kFasterGetHitRate) out.speed[1] += prop.value;
        if (prop.stat == d2s::kFasterAttackRate) out.speed[2] += prop.value;
        if (prop.stat == d2s::kMagicFind) out.find += prop.value;
        if (prop.stat == d2s::kAllSkills || (prop.stat == 83 && prop.param == header.cls)) out.skills += prop.value;
        // Replace the item score's raw resistance credit with the effective value.
        if (std::ranges::contains(res, prop.stat)) out.score -= advisory_property(world, hero, prop);
    }
    for (std::size_t i = 0; i < 4; ++i) {
        out.resist[i] = int(panel.res[i]);
        out.score += advisory_property(world, hero, { .stat = res[i], .value = out.resist[i] });
    }
    measure(world, hero, items, out);
    // For timed actions the gain comes from crossing a tick boundary.
    constexpr int rates[] = { d2s::kFasterCastRate, d2s::kFasterGetHitRate, d2s::kFasterAttackRate };
    for (std::size_t i = 0; i < 3; ++i)
        if (out.ticks[i]) out.score -= advisory_property(world, hero, { .stat = rates[i], .value = out.speed[i] });
    return out;
}

struct Spare { const Item* item; std::string source; int key = -1; };

std::vector<Spare> spares(const World& world) {
    std::vector<Spare> result;
    const auto add = [&](const Item& item, std::string source) {
        if (!item.identified || !rules::item_usable(item) || (item.max_durability > 0 && item.durability <= 0)) return;
        const auto& bases = world.game_data->rules.item_base;
        const auto base = bases.find(item.code);
        if (base != bases.end() && base->second.quest > 0) return;
        if (!rules::info_of(world.game_data->rules, item)) return;
        source += std::format(" [{},{}]", item.column + 1, item.row + 1);
        if (world.by_hand.has(item)) source += " (manual)";
        result.push_back({ &item, std::move(source) });
    };
    for (const auto& player : world.players)
        for (const auto& item : player->character.items)
            if (item.location == place::kStored && (item.panel == grid::kInventory || item.panel == grid::kStash))
                add(item, player->character.name + (item.panel == grid::kInventory ? " bag" : " stash"));
    if (world.shared_stash && world.shares_stash(world.lead())) {
        int index = 0;
        for (const auto& tab : world.shared_stash->tabs) {
            ++index;
            for (const auto& item : tab.items) add(item, std::format("Shared tab {}", index));
        }
    }
    return result;
}

constexpr const char* slots[] = { "", "Head", "Amulet", "Armor", "Right hand", "Left hand",
                                  "Right ring", "Left ring", "Belt", "Boots", "Gloves" };

// Evaluate against a copy with the displaced piece removed. A swap must
// neither borrow its predecessor's strength nor disable another active item.
bool replace(const game::GameData& data, int cls, Items& trial, const d2s::Stats& stats, const Item& item, int slot) {
    std::erase_if(trial, [&](const Item& old) { return old.location == place::kEquipped && old.slot == slot; });
    game::refresh_set_lists(data, trial);
    const auto wearer = [&] { return game::wearer(data, cls, trial, stats); };
    const auto level = [&](const Item& piece) { return game::required_level(data, piece, cls); };
    const auto who = wearer();
    if (!rules::can_wear(data.rules, item, slot, who, level(item))) return false;
    if (slot == body::kRightArm || slot == body::kLeftArm) {
        const auto* other = worn(trial, slot == body::kRightArm ? body::kLeftArm : body::kRightArm);
        if (other && !rules::hands_ok(data.rules, item, *other, who)) return false;
    }
    trial.push_back(item);
    trial.back().slot = slot;
    trial.back().location = place::kEquipped;
    trial.back().panel = 0;
    game::refresh_set_lists(data, trial);
    rules::settle_requirements(data.rules, trial, wearer, level);
    return std::ranges::all_of(trial, game::gear_active);
}

std::string explain(const GearReading& was, const GearReading& then, bool caster, bool traps) {
    if (traps && then.ticks[2] && then.ticks[2] < was.ticks[2]) return "Traps go down faster";
    if (caster && !traps && then.ticks[0] && then.ticks[0] < was.ticks[0]) return "Faster standard cast";
    if (!caster && then.ticks[2] && then.ticks[2] < was.ticks[2]) return "Faster basic attack";
    if (then.ticks[1] && then.ticks[1] < was.ticks[1]) return "Faster hit recovery";
    if (!caster && then.damage > was.damage) return "Higher weapon damage";
    if (then.skills > was.skills) return "More class or all skills";
    if (then.life > was.life) return "More life";
    if (std::ranges::min(then.resist) > std::ranges::min(was.resist)) return "Stronger weakest resistance";
    if (then.find > was.find) return "More magic find";
    return "Higher build score";
}

void merc_options(const World& world, const Hero& hero, const std::vector<Spare>& pool, std::vector<GearTip>& tips) {
    if (!hero.merc || hero.companion.hired) return;
    const auto& data = *world.game_data;
    const auto& header = hero.character.header;
    const auto& state = hero.merc_st;
    const auto* row = rules::hireling_row(data.rules, header.expansion(), int(header.merc_type), state.level);
    if (!row) return;
    // Conservative comparison with base requirements and a physical weapon estimate.
    const auto rating = [&](const Item* item) {
        GearReading sum;
        if (!item) return sum;
        sum.defense = std::max(0, item->defense);
        int enhanced = 0;
        const auto add = [&](const auto& props) {
            for (const auto& prop : props) {
                if (prop.stat == d2s::kMaxDamagePercent) enhanced += prop.value;
                if (prop.stat == d2s::kLifeDrainMinDamage) sum.score += 6.f * float(prop.value);
                if (prop.stat == d2s::kFasterAttackRate) sum.speed[2] += prop.value;
                if (prop.stat == d2s::kMaxLife) sum.life += prop.value;
                if (prop.stat == d2s::kAllSkills) sum.skills += prop.value;
                if (prop.stat == d2s::kMagicFind) sum.find += prop.value;
                if (prop.stat == d2s::kFireResist) sum.resist[0] += prop.value;
                if (prop.stat == d2s::kColdResist) sum.resist[1] += prop.value;
                if (prop.stat == d2s::kLightningResist) sum.resist[2] += prop.value;
                if (prop.stat == d2s::kPoisonResist) sum.resist[3] += prop.value;
            }
        };
        add(item->props);
        for (const auto& socket : item->socketed_items) add(rules::socket_props(data.rules, *item, socket));
        const auto base = data.rules.item_base.find(item->code);
        if (base != data.rules.item_base.end() && rules::info_of(data.rules, *item) && rules::info_of(data.rules, *item)->kind == 2)
            sum.damage = int(float(base->second.mindam + base->second.maxdam) * 0.5f * (1.f + float(enhanced) / 100.f) * (item->ethereal ? 1.5f : 1.f));
        sum.score += 2.f * float(sum.damage);
        for (int value : sum.resist) sum.score += float(value);
        sum.score += float(sum.defense) / 10.f + float(sum.life + sum.speed[2] + 20 * sum.skills);
        return sum;
    };
    for (const auto& spare : pool) {
        const int slot = rules::merc_slot(data.rules, *spare.item, row->cls, int(state.str), int(state.dex), state.level, game::required_level(data, *spare.item, -1));
        if (slot <= 0 || slot > body::kLast) continue;
        const auto& equipped = hero.character.merc_items;
        const auto found = std::ranges::find(equipped, slot, &Item::slot);
        const auto* old = found == equipped.end() ? nullptr : &*found;
        if (old && old->runeword) continue;
        const auto was = rating(old), then = rating(spare.item);
        if (then.score > was.score + 1.f)
            tips.push_back({ hero.character.name + " merc", slots[slot], label(world, old), label(world, spare.item),
                             spare.source, "Compare item bonuses", was, then, then.score - was.score, 0, true, {}, spare.key, slot });
    }
}

void hero_options(const World& world, const Hero& hero, const std::vector<Spare>& pool, std::vector<GearTip>& tips, bool singles = false) {
    const auto& data = *world.game_data;
    const auto& own = hero.character;
    const int cls = own.header.cls, level = int(own.stats.get(d2s::kLevel));
    if (cls < 0 || cls >= 7 || level <= 0) return;
    const bool caster = casts_spells(world, hero), traps = lays_traps(world, hero);
    Items active;
    for (const auto& item : own.items)
        if (game::gear_active(item)) active.push_back(item);
    const auto before = read_gear(world, hero, active, own.stats);
    const auto who = game::wearer(data, cls, active, own.stats);
    std::vector<const Spare*> rings;
    for (const auto& spare : pool) {
        const auto& item = *spare.item;
        const int needed = game::required_level(data, item, cls);
        if (needed > level + (singles ? 0 : 10) || needed > 99) continue;
        auto eligible = who;
        eligible.lvl = std::max(level, needed);
        for (int slot = body::kFirst; slot <= body::kLast; ++slot) {
            if (!rules::can_wear(data.rules, item, slot, eligible, needed)) continue;
            auto stats = own.stats;
            stats.values[d2s::kLevel] = eligible.lvl;
            auto trial = active;
            if (!replace(data, cls, trial, stats, item, slot)) continue;
            const auto was = needed > level ? read_gear(world, hero, active, stats) : before;
            const auto then = read_gear(world, hero, trial, stats);
            // A shield where a Barbarian's only pike was: bare hands swing faster, and it topped the list.
            if (was.damage > 0 && then.damage == 0) continue;
            const float gain = then.score - was.score + timing_gain(was, then, caster && !traps);
            if ((slot == body::kRightRing || slot == body::kLeftRing) && needed <= level &&
                (rings.empty() || rings.back() != &spare)) rings.push_back(&spare);
            if (gain <= 1.f) continue;
            tips.push_back({ own.name, slots[slot], label(world, worn(active, slot)), label(world, &item),
                             spare.source, explain(was, then, caster, traps), was, then, gain, needed > level ? needed : 0, false, {}, spare.key, slot });
        }
    }
    if (singles) { merc_options(world, hero, pool, tips); return; }
    // Bound the pair search even for large shared stashes.
    std::ranges::stable_sort(rings, std::greater{}, [&](const Spare* spare) { return gear_score(world, hero, *spare->item); });
    if (rings.size() > 8) rings.resize(8);
    for (const auto* right : rings) for (const auto* left : rings) {
        if (right == left) continue;
        auto trial = active;
        if (!replace(data, cls, trial, own.stats, *right->item, body::kRightRing)
            || !replace(data, cls, trial, own.stats, *left->item, body::kLeftRing)) continue;
        const auto then = read_gear(world, hero, trial, own.stats);
        const float gain = then.score - before.score + timing_gain(before, then, caster && !traps);
        if (gain <= 1.f) continue;
        tips.push_back({ own.name, "Both rings", label(world, worn(active, body::kRightRing)) + " + " + label(world, worn(active, body::kLeftRing)),
                         label(world, right->item) + " + " + label(world, left->item), right->source + " + " + left->source,
                         explain(before, then, caster, traps), before, then, gain });
    }
    merc_options(world, hero, pool, tips);
}
}  // namespace

PartyPlan plan_party_gear(const World& world, std::string_view priority) {
    PartyPlan plan;
    if (!world.game_data || world.players.empty()) return plan;
    plan.shared = world.shared_stash && world.shares_stash(world.lead());
    auto pool = spares(world);
    std::erase_if(pool, [&](const Spare& spare) {
        const auto* info = rules::info_of(world.game_data->rules, *spare.item);
        const auto& types = world.game_data->rules.types;
        const auto type = types.find(info->type);
        return world.by_hand.has(*spare.item) || type == types.end() || type->second.body[0] <= 0;
    });
    const int initial = int(pool.size());
    int focus = -1;
    // An equipped piece is only released by an actual earlier recommendation.
    // Keep each original object distinct, including identical rolls in different grids.
    std::vector<std::array<int, body::kLast + 1>> releases;
    for (const auto& hero : world.players) {
        const auto& own = hero->character;
        if (own.name == priority && !priority.empty()) {
            focus = int(plan.heroes.size());
            plan.priority = own.name;
        }
        plan.heroes.push_back(own.name);
        auto& row = releases.emplace_back();
        row.fill(-1);
        for (int slot = body::kFirst; slot <= body::kLast; ++slot) {
            const auto* item = worn(own.items, slot);
            if (!item || !game::gear_active(*item) || !item->identified || world.by_hand.has(*item)) continue;
            const auto& bases = world.game_data->rules.item_base;
            const auto base = bases.find(item->code);
            if (base == bases.end() || base->second.quest > 0) continue;
            row[std::size_t(slot)] = int(pool.size());
            pool.push_back({ item, own.name + " / " + slots[slot] });
        }
    }
    if (!initial) return plan;
    for (std::size_t i = 0; i < pool.size(); ++i) pool[i].key = int(i);
    std::vector<GearOffer> offers;
    for (std::size_t i = 0; i < world.players.size(); ++i) {
        const auto& hero = *world.players[i];
        std::vector<GearTip> tips;
        hero_options(world, hero, pool, tips, true);
        for (auto& tip : tips) {
            if (tip.required || tip.key < 0) continue;
            const auto slot = std::size_t(tip.body_slot);
            if (slot == 0 || slot > body::kLast) continue;
            if (!tip.merc && std::ranges::contains(releases[i], tip.key)) continue;
            const auto& items = tip.merc ? hero.character.merc_items : hero.character.items;
            const auto* current = worn(items, tip.body_slot);
            if (current && (world.by_hand.has(*current) || !game::gear_active(*current))) continue;
            offers.push_back({ int(i), tip.key, tip.merc ? -1 : releases[i][slot], std::move(tip) });
        }
    }
    plan.moves = allocate_gear(offers, initial, int(pool.size()), int(plan.heroes.size()), focus);
    return plan;
}

std::vector<GearTip> advise_gear(const World& world) {
    if (!world.game_data || world.players.empty()) return {};
    const auto pool = spares(world);
    if (pool.empty()) return {};
    std::vector<GearTip> tips;
    for (const auto& hero : world.players) hero_options(world, *hero, pool, tips);
    auto best = rank_gear(std::move(tips));
    for (auto& tip : best) {
        if (tip.merc || tip.required || tip.slot == "Both rings" || world.players.size() < 2) continue;
        const auto owner = std::ranges::find_if(world.players, [&](const auto& player) { return player->character.name == tip.hero; });
        if (owner == world.players.end()) continue;
        const auto slot = std::ranges::find(slots, tip.slot);
        if (slot == std::end(slots)) continue;
        const auto* old = worn((*owner)->character.items, int(slot - slots));
        if (!old || !game::gear_active(*old) || world.by_hand.has(*old)) continue;
        std::vector<GearTip> alternatives;
        for (const auto& other : world.players)
            if (other.get() != owner->get()) hero_options(world, *other, { { old, tip.hero } }, alternatives);
        auto ranked = rank_gear(std::move(alternatives));
        if (!ranked.empty() && !ranked.front().required && !ranked.front().merc) tip.recipient = ranked.front().hero;
    }
    return best;
}

std::vector<GearTip> rank_gear(std::vector<GearTip> tips) {
    std::ranges::stable_sort(tips, [](const GearTip& was, const GearTip& then) {
        if (was.required != then.required) return was.required < then.required;
        if (was.merc != then.merc) return !was.merc;
        return was.gain > then.gain;
    });
    // One best option per recipient, slot and time horizon.
    std::vector<GearTip> best;
    for (auto& tip : tips)
        if (std::ranges::none_of(best, [&](const GearTip& prior) {
                const auto ring = [](const std::string& slot) { return slot == "Right ring" || slot == "Left ring"; };
                return prior.hero == tip.hero && prior.merc == tip.merc && bool(prior.required) == bool(tip.required)
                    && (prior.slot == tip.slot || (ring(prior.slot) && ring(tip.slot)));
            })) best.push_back(std::move(tip));
    return best;
}
}  // namespace d2d::autopilot
