// SPDX-License-Identifier: GPL-3.0-or-later
#include "runewords.hpp"

#include "crafting.hpp"
#include "gear.hpp"
#include "loot_filter.hpp"
#include "sharing.hpp"
#include "surplus.hpp"

#include <gamedata.hpp>
#include <inventory.hpp>
#include <item_gen.hpp>
#include <item_price.hpp>
#include <item_text.hpp>
#include <level.hpp>
#include <merc.hpp>
#include <quests.hpp>
#include <wear.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <initializer_list>
#include <map>
#include <string>
#include <utility>

namespace d2d::autopilot {

namespace {

using d2d::d2s::Item;
using d2d::game::World;
using Hero = d2d::game::World::Player;
namespace body = d2d::d2s::body_location;
namespace place = d2d::d2s::item_location;
namespace panel = d2d::d2s::item_panel;

constexpr int kElsewhere = -2;                  // no item of the hero's has it
constexpr int kDesertGuard = 338;               // Hireling.txt Class: Act 2's, a spear or polearm in hand

enum class Role { anyone, shield, melee_shield, caster, mercenary, both_hands };

// In the order the runes go: Stealth while the party levels, the mercenary's Meditation for everyone, Spirit for the
// casters, Rhyme's Cannot Be Frozen for whoever strikes from close by, Ancients' Pledge for the shields left, Steel for
// each hand of a Barbarian with two weapons: at level 18 two flails of it do 156 damage a second, two scepters 45.
// Honor is that Barbarian's alone in Hell, where only damage gets him on: over 150 minutes in its first act 47 million
// experience with his own weapons, 57 with one Divine Scepter of it, 69 with two; a flail of it did nothing (44).
struct Word {
    Role role;
    const char* sample;                          // a base to weigh it on
    int slot;
    std::array<std::string_view, 5> runes;
};
constexpr std::array kWords{
    Word{ Role::anyone, "qui", body::kTorso, { "r07", "r05" } },                     // Stealth: Tal Eth
    Word{ Role::mercenary, "hal", 0, { "r08", "r03", "r07", "r12" } },               // Insight: Ral Tir Tal Sol
    Word{ Role::caster, "crs", body::kRightArm, { "r07", "r10", "r09", "r11" } },    // Spirit: Tal Thul Ort Amn
    Word{ Role::melee_shield, "bsh", body::kLeftArm, { "r13", "r05" } },             // Rhyme: Shael Eth
    Word{ Role::shield, "kit", body::kLeftArm, { "r08", "r09", "r07" } },            // Ancients' Pledge: Ral Ort Tal
    Word{ Role::both_hands, "fla", body::kRightArm, { "r03", "r01" } },              // Steel: Tir El
    Word{ Role::both_hands, "9ws", body::kRightArm, { "r11", "r01", "r06", "r03", "r12" } },    // Honor: Amn El Ith Tir Sol
};
constexpr const Word& kInsight = kWords[1];
constexpr const Word& kSpirit = kWords[2];
constexpr const Word& kPledge = kWords[4];
constexpr const Word& kSteel = kWords[5];
constexpr const Word& kHonor = kWords[6];

// How many of it one hero has use for.
int copies(const World& world, const Hero& hero, const Word& word) { return word.role == Role::both_hands || (word.role == Role::caster && sings(world, hero)) ? 2 : 1; }

int length(const Word& word) { return int(std::ranges::count_if(word.runes, [](std::string_view rune) { return !rune.empty(); })); }

bool plain_base(const Item& item) {
    return item.identified && item.socketed && !item.runeword && item.socketed_items.empty() && (item.quality == 2 || item.quality == 3);
}

// Whether a base is worth Honor's five runes: from a Divine Scepter's or a Knout's blow, twice a flail's.
bool heavy_enough(const World& world, const Item& item) {
    constexpr int kLeast = 40;                      // its least and most damage together
    const auto base = world.game_data->rules.item_base.find(item.code);
    return base != world.game_data->rules.item_base.end() && base->second.min_1h + base->second.max_1h >= kLeast;
}

// `base` with the word's runes in it; no runeword (the ladder's, a wrong kind of base): as it was.
Item made_of(const World& world, Item base, const Word& word) {
    if (base.sockets != length(word)) return base;
    for (const auto rune : word.runes) {
        if (rune.empty()) break;
        auto& filler = base.socketed_items.emplace_back();
        filler.code = rune;
        filler.identified = true;
        filler.location = place::kSocketed;
    }
    if (!d2d::rules::make_runeword(world.game_data->rules, base)) base.socketed_items.clear();
    return base;
}

Item sample_of(const World& world, const Word& word, const char* code) {
    Item base;
    base.code = code;
    base.identified = base.socketed = true;
    base.sockets = length(word);
    return made_of(world, std::move(base), word);
}

const Item* worn_at(const Hero& hero, int slot) {
    const auto found = std::ranges::find_if(hero.character.items, [&](const Item& item) { return item.location == place::kEquipped && item.slot == slot; });
    return found == hero.character.items.end() ? nullptr : &*found;
}

// In the bags or the stash; what lies in the Cube is another errand's.
bool stored(const Item& item) { return item.location == place::kStored && (item.panel == panel::kInventory || item.panel == panel::kStash); }

bool is_shield(const World& world, const Item& item) {
    const auto* info = d2d::rules::info_of(world.game_data->rules, item);
    return info && info->kind == 1;
}

// A leader a person plays keeps their own runes, and makes their own.
bool in_party(const Hero& hero) { return hero.autopiloted || hero.offline_follower; }

// Whether the hero is due the word: its kind of hero, and the word better than what it wears or has made already.
bool due(const World& world, const Hero& hero, const Word& word) {
    if (!hero.character.expansion) return false;
    const bool paladin = hero.character.character_class == d2d::d2s::kPaladin;
    const auto& items = hero.character.items;
    // The Paladin's Spirit is a shield of his own kind: his weapon hand has the skills already.
    const bool spirit_shield = word.role == Role::caster && paladin;
    const auto made = sample_of(world, word, spirit_shield ? "pa3" : word.sample);
    if (!made.runeword) return false;
    const auto same = [&](const Item& item) { return item.runeword && item.runeword_id == made.runeword_id; };
    if (std::ranges::count_if(items, same) >= copies(world, hero, word)) return false;
    if (word.role == Role::mercenary) return &hero == &world.lead() && !hero.companion.hired && std::ranges::none_of(hero.character.merc_items, same);
    const int slot = spirit_shield ? int(body::kLeftArm) : word.slot;
    const auto* worn = worn_at(hero, slot);
    if (word.role == Role::both_hands) {
        if (!swings_both(world, hero)) return false;
        // In a party he shouts, and the runes are others'. Alone not before he could wear it: Steel wants the same two.
        if (&word == &kHonor && (world.players.size() > 1 || !hero.autopiloted
            || hero.character.stats.get(d2d::d2s::kLevel) < d2d::game::required_level(*world.game_data, made, hero.character.header.cls))) return false;
    }
    if (copies(world, hero, word) == 2) {
        const auto* other = worn_at(hero, body::kLeftArm);                        // in place of the weaker
        if (!worn || !other || is_shield(world, *other)) return true;
        if (gear_score(world, hero, *other) < gear_score(world, hero, *worn)) worn = other;
    }
    const bool caster = casts_spells(world, hero);
    if (word.role == Role::caster && !caster) return false;
    if (word.role == Role::melee_shield && caster) return false;
    if (word.role == Role::shield || word.role == Role::melee_shield) {
        // Into an empty hand too, but never in place of a weapon's second hand, nor the Amazon's: hers throw and thrust.
        const auto* weapon = worn_at(hero, body::kRightArm);
        const auto* held = weapon ? d2d::rules::info_of(world.game_data->rules, *weapon) : nullptr;
        if (hero.character.character_class == d2d::d2s::kAmazon || (held && held->two_handed) || (worn && !is_shield(world, *worn))) return false;
    }
    return !worn || gear_score(world, hero, made) > gear_score(world, hero, *worn) * 1.05f + 1.f;
}

using Runes = std::map<std::string_view, int>;

// Every rune in the party's bags and the leader's stash.
Runes held_runes(const World& world) {
    Runes held;
    for (const auto& word : kWords)
        for (const auto rune : word.runes)
            if (!rune.empty()) held.emplace(rune, 0);
    for (const auto& hero : world.players) {
        if (!in_party(*hero)) continue;
        for (const auto& item : hero->character.items)
            if (const auto rune = held.find(item.code); rune != held.end() && stored(item)) ++rune->second;
    }
    return held;
}

struct Claim { const Hero* hero; const Word* word; };

bool guard_takes(const World& world, const Hero& hero, const Item& weapon);

// Whether the hero could make it once the runes come: a base of its own, or for Insight a guard to hold it.
bool prepared(const World& world, const Hero& hero, const Word& word) {
    const auto& header = hero.character.header;
    if (word.role == Role::mercenary && !(header.merc_seed != 0 && guard_with(world, int(header.merc_type), merc_level(world, hero), {}))) return false;
    return std::ranges::any_of(hero.character.items, [&](const Item& item) {
        if (!stored(item) || item.sockets != length(word) || !plain_base(item)) return false;
        const auto made = made_of(world, item, word);
        return made.runeword && (word.role != Role::mercenary || guard_takes(world, hero, made)); });
}

// Who can make what with the runes held, first come by kWords' order. A set not whole yet keeps what there is of it.
// Those with a base at hand go before the rest, or runes would wait on a base nobody has.
// From Nightmare on a whole Insight goes first of all: its Meditation is everyone's mana. A whole Ancients' Pledge is
// next: Qual-Kehk gives its three runes for the prisoners.
std::vector<Claim> claims(const World& world) {
    auto held = held_runes(world);
    std::vector<Claim> ready;
    const auto take = [&](const Hero& hero, const Word& word, bool part) {
        auto left = held;
        bool whole = true;
        for (const auto rune : word.runes) {
            if (rune.empty()) break;
            auto& count = left[rune];
            if (count > 0) --count;
            else whole = false;
        }
        if (whole) ready.push_back({ &hero, &word });
        if (whole || part) held = std::move(left);
        return whole;
    };
    const auto each = [&](const Word& word, bool part, bool ready_base) {
        for (const bool casters : { true, false })
            for (const auto& hero : world.players)
                if (in_party(*hero) && casts_spells(world, *hero) == casters && due(world, *hero, word) && (!ready_base || prepared(world, *hero, word))
                    && std::ranges::none_of(ready, [&](const Claim& claim) { return claim.hero == hero.get() && claim.word == &word; }))
                    take(*hero, word, part);
    };
    const bool normal = world.lead().character.header.active_difficulty() == 0;
    // Back from Nightmare for its runes (Brain::rune_run), Normal's Baal dead, it goes first there too.
    const bool waiting = !normal || d2d::rules::quest::bit(world.lead().character.header.quests[0], d2d::rules::EveQuest::kQuest, 0);
    if (waiting) each(kInsight, false, true);
    if (normal) each(kSteel, false, true);                       // there's another Tir long before there's a Sol
    // One set of its runes is kept for it, whole or not, once everyone has a Stealth: a party without a Tal left
    // farmed Nightmare's Countess for one with the rest in hand.
    const bool reserved = waiting || std::ranges::none_of(world.players, [&](const auto& hero) { return in_party(*hero) && due(world, *hero, kWords[0]); });
    if (reserved) each(kInsight, true, false);
    each(kPledge, false, true);
    // In Normal nothing but these takes a Tal or an Eth while someone's Stealth waits for its other rune.
    for (const auto& word : kWords)
        if ((!normal && &word != &kInsight) || &word == &kWords[0]) each(word, false, true);
    each(kPledge, false, false);
    for (const auto& word : kWords)
        if (!reserved || &word != &kInsight) each(word, true, false);
    return ready;
}

// Where the hero's mercenary would wear it, 0 nowhere (merc_slot).
int merc_slot_for(const World& world, const Hero& hero, const Item& item) {
    if (!hero.merc) return 0;
    const auto gear = world.fight.merc_gear(hero);
    const auto* row = d2d::rules::hireling_row(world.game_data->rules, hero.character.header.expansion(), int(hero.character.header.merc_type), hero.merc_st.level);
    return !row ? 0 : d2d::rules::merc_slot(world.game_data->rules, item, row->cls, int(hero.merc_st.str + gear.sum[std::size_t(d2d::d2s::kStr)]),
                                            int(hero.merc_st.dex + gear.sum[std::size_t(d2d::d2s::kDex)]), hero.merc_st.level, d2d::game::required_level(*world.game_data, item, -1));
}

int life_stolen(const Item& item) {
    int percent = 0;
    for (const auto& prop : item.props)
        if (prop.stat == d2d::d2s::kLifeDrainMinDamage) percent += int(prop.value);
    return percent;
}

// What a helm is worth to the hero's mercenary: the life it steals, and what it takes off a blow once his resistances are
// at their most with it on. Alex's: a Vampire Gaze then, a Tal Rasha's Horadric Crest while he can use its resistances.
int helm_worth(const World& world, const Hero& hero, const Item& helm) {
    const int stolen = helm.runeword ? 0 : life_stolen(helm);
    if (stolen <= 0) return 0;
    auto sum = world.fight.merc_gear(hero).sum;
    const auto count = [&](const Item& item, int sign) {
        const auto add = [&](const std::vector<d2d::d2s::ItemProp>& props) {
            for (const auto& prop : props) if (prop.stat >= 0 && std::size_t(prop.stat) < sum.size()) sum[std::size_t(prop.stat)] += prop.value * sign;
        };
        add(item.props);
        for (const auto& filler : item.socketed_items) add(d2d::rules::socket_props(world.game_data->rules, item, filler));
    };
    const auto worn = std::ranges::find(hero.character.merc_items, int(body::kHead), &Item::slot);
    if (worn != hero.character.merc_items.end()) count(*worn, -1);
    count(helm, 1);
    constexpr int kMost = 75;
    const auto penalty = world.game_data->resist_penalty[std::size_t(std::clamp(int(hero.character.header.active_difficulty()), 0, 2))];
    const bool full = std::ranges::all_of(std::array{ d2d::d2s::kFireResist, d2d::d2s::kLightningResist, d2d::d2s::kColdResist },
                                          [&](int stat) { return hero.merc_st.resist + sum[std::size_t(stat)] + penalty >= kMost; });
    int off_a_blow = 0;
    for (const auto& prop : helm.props)
        if (prop.stat == d2d::d2s::kDamageResist) off_a_blow += int(prop.value);
    return stolen + (full ? off_a_blow : 0);
}

// What a mercenary has of worth stays on it: a runeword, a unique or a set piece is someone's choice.
bool kept(const Item& worn) { return worn.runeword || worn.quality == 5 || worn.quality == 7; }

// Whose mercenary gets a helm for the life it steals (helm_worth): the leader's first, then, for a follower's find, a follower's.
// nullptr nobody's. A leader a person plays sees to their own.
const Hero* helm_for(const World& world, const Item& item) {
    const int stolen = item.runeword ? 0 : life_stolen(item);
    if (stolen <= 0) return nullptr;
    const auto found = std::ranges::find_if(world.players, [&](const auto& hero) {
        const bool leads = hero.get() == &world.lead();
        if (hero->companion.hired || (leads ? !hero->autopiloted : world.actor == &world.lead() || !hero->offline_follower)) return false;
        if (merc_slot_for(world, *hero, item) != body::kHead) return false;
        const auto worn = std::ranges::find(hero->character.merc_items, int(body::kHead), &Item::slot);
        return worn == hero->character.merc_items.end()
            || (!worn->runeword && !world.by_hand.has(*worn) && helm_worth(world, *hero, *worn) < helm_worth(world, *hero, item) && (life_stolen(*worn) > 0 || !kept(*worn)));
    });
    return found == world.players.end() ? nullptr : found->get();
}

// The base's two-handed damage at most, half more when it's ethereal: a mercenary's doesn't wear out.
int strength_of(const World& world, const Item& weapon) {
    const auto base = world.game_data->rules.item_base.find(weapon.code);
    return base == world.game_data->rules.item_base.end() ? 0 : base->second.max_2h * (weapon.ethereal ? 3 : 2) / 2;
}

// Whether a guard of this hire id and experience could hold it, bare as it's hired.
bool guard_holds(const World& world, int hire_id, std::uint32_t experience, const Item& item) {
    const auto& tables = world.game_data->rules;
    const auto stats = d2d::rules::merc_stats(tables, world.actor->character.header.expansion(), hire_id, experience);
    return guard_with(world, hire_id, stats.level, {}) && d2d::rules::merc_slot(tables, item, kDesertGuard, int(stats.str), int(stats.dex), stats.level, d2d::game::required_level(*world.game_data, item, -1)) == body::kRightArm;
}

// The guard of a difficulty (1..3) the hero would hire, about its level, nullptr none for sale; its experience in `learnt`.
const d2d::rules::Hireling* guard_for_hire(const World& world, const Hero& hero, int difficulty, std::uint32_t& learnt) {
    const auto& rows = world.game_data->rules.hirelings;
    const auto guard = std::ranges::find_if(rows, [&](const auto& row) { return row.version >= 100 && row.cls == kDesertGuard && row.difficulty == difficulty; });
    if (guard == rows.end()) return nullptr;
    constexpr int kLevelsUnder = 5;                 // the hero's level: what's for hire is about there
    const std::int64_t level = std::max<std::int64_t>(hero.character.stats.get(d2d::d2s::kLevel) - kLevelsUnder, 1);
    learnt = std::uint32_t((level + 1) * guard->exp_per_level * level * level);
    return &*guard;
}

// Whether the hero's guard could hold it, dead or alive, or while it has none, or Normal's, the one Nightmare has for hire.
bool guard_takes(const World& world, const Hero& hero, const Item& weapon) {
    if (merc_slot_for(world, hero, weapon) == body::kRightArm) return true;
    const auto& header = hero.character.header;
    const bool guarded = header.merc_seed != 0 && guard_with(world, int(header.merc_type), merc_level(world, hero), {});
    if (guarded && guard_holds(world, int(header.merc_type), header.merc_exp, weapon)) return true;
    if (guarded && header.active_difficulty() > 0) return false;
    std::uint32_t learnt = 0;
    const auto* guard = guard_for_hire(world, hero, std::max(header.active_difficulty(), 1) + 1, learnt);
    return guard && guard_holds(world, guard->id, learnt, weapon);
}

// A magic spear or polearm at least, that the acting follower has no use for itself.
bool worth_arming(const World& world, const Item& item) {
    return item.identified && !item.runeword && item.quality >= 4 && strength_of(world, item) > 0 && !improves(world, item) && !base_wanted(world, item);
}

// A weapon to have ready for the guard the acting follower would hire then (mercenary_deal), the strongest found.
// Only as far as Act 2, where they're for hire; after it the bags are for loot.
bool awaits_guard(const World& world, const Item& item) {
    const auto& hero = *world.actor;
    if (!hero.character.expansion || insight_first(world) || world.act() > 1 || !worth_arming(world, item)) return false;
    std::uint32_t learnt = 0;
    const auto* guard = guard_for_hire(world, hero, hero.character.header.active_difficulty() + 1, learnt);
    if (!guard || !guard_holds(world, guard->id, learnt, item)) return false;
    return std::ranges::none_of(hero.character.items, [&](const Item& other) {
        const int more = strength_of(world, other) - strength_of(world, item);
        return other.id != item.id && stored(other) && (more > 0 || (more == 0 && other.id < item.id)) && worth_arming(world, other);
    });
}

// Whether the hero's mercenary is a guard who's down: the leader is often home for just that, and shops before it's back.
bool guard_fallen(const World& world, const Hero& hero) {
    const auto& header = hero.character.header;
    return header.merc_seed != 0 && header.merc_dead && guard_with(world, int(header.merc_type), merc_level(world, hero), {});
}

// A spear or polearm for the acting hero's guard, one the hero has no use for: a guard's own damage counts only
// with a two-handed weapon in hand (Fight::merc_fighter's sums), and it's hired without one. The leader's gets one in
// Normal, once it has the guard, as it buys one then (guard_purchase): from Nightmare on that hand is for Insight.
bool guard_weapon(const World& world, const Item& item) {
    const auto& hero = *world.actor;
    const bool leads = &hero == &world.lead();
    if (leads ? !hero.autopiloted || hero.character.header.active_difficulty() > 0 : !hero.offline_follower) return false;
    if (hero.companion.hired || !item.identified || item.runeword) return false;
    const auto worn = std::ranges::find(hero.character.merc_items, int(body::kRightArm), &Item::slot);
    const bool armed = worn != hero.character.merc_items.end();
    const bool fallen = leads && guard_fallen(world, hero);
    if (!fallen && (!hero.merc || !guard_with(world, int(hero.character.header.merc_type), hero.merc_st.level, {}))) return !leads && !armed && awaits_guard(world, item);
    if (fallen ? !guard_holds(world, int(hero.character.header.merc_type), hero.character.header.merc_exp, item) : merc_slot_for(world, hero, item) != body::kRightArm) return false;
    if (armed && (kept(*worn) || cube_polearm(world, *worn) || (fallen && world.players.size() < 2))) return false;      // nor a second for the dead
    if (cube_polearm(world, item) && (!armed || worn->quality < 4)) return true;      // made for it
    if (improves(world, item) || base_wanted(world, item)) return false;
    return strength_of(world, item) > (armed ? strength_of(world, *worn) : 0);
}

// What a piece of armour is worth to a mercenary: its defense, and life and resistances beside that.
int shelter_of(const World& world, const Item& item) {
    constexpr int kResistWorth = 4, kLifeWorth = 2;
    int percent = 0, worth = 0;
    const auto add = [&](const std::vector<d2d::d2s::ItemProp>& props) {
        for (const auto& prop : props) {
            if (prop.stat == d2d::d2s::kArmorPercent) percent += int(prop.value);
            else if (prop.stat == d2d::d2s::kMaxLife) worth += int(prop.value) * kLifeWorth;
            else if (prop.stat == d2d::d2s::kFireResist || prop.stat == d2d::d2s::kLightningResist || prop.stat == d2d::d2s::kColdResist) worth += int(prop.value) * kResistWorth;
        }
    };
    add(item.props);
    for (const auto& filler : item.socketed_items) add(d2d::rules::socket_props(world.game_data->rules, item, filler));
    return worth + std::max(int(item.defense), 0) * (100 + percent) / 100;
}

// Where the acting hero's mercenary would wear a piece of armour, dead or alive, 0 nowhere.
int armour_slot(const World& world, const Item& item) {
    const auto& hero = *world.actor;
    const auto& header = hero.character.header;
    int slot = 0;
    if (hero.merc) slot = merc_slot_for(world, hero, item);
    else if (header.merc_seed != 0 && header.merc_dead) {
        const auto& tables = world.game_data->rules;
        const auto stats = d2d::rules::merc_stats(tables, header.expansion(), int(header.merc_type), header.merc_exp);
        if (const auto* row = d2d::rules::hireling_row(tables, header.expansion(), int(header.merc_type), stats.level))
            slot = d2d::rules::merc_slot(tables, item, row->cls, int(stats.str), int(stats.dex), stats.level, d2d::game::required_level(*world.game_data, item, -1));
    }
    return slot == body::kTorso || slot == body::kHead ? slot : 0;
}

// Armour or a helm for the acting hero's mercenary, one the hero has no use for: he's hired bare and stayed so. Only for
// the guard with Holy Freeze: another is hired in any other's place, which would lose it (hiring). Not one that'd sell
// for more than a quarter of the gold there is: a poor Barbarian kept 25,000 gold's worth for a dead one he had no gold
// to raise.
bool guard_armour(const World& world, const Item& item) {
    const auto& hero = *world.actor;
    if (&hero == &world.lead() ? !hero.autopiloted : !hero.offline_follower) return false;
    if (hero.companion.hired || !item.identified || item.runeword || kept(item) || item.quality > 6) return false;
    const int slot = armour_slot(world, item);
    if (slot == 0) return false;
    constexpr int kGoldShare = 4;
    if (d2d::rules::item_price(world.game_data->rules, item, "akara", true, hero.character.header) * std::int64_t(kGoldShare) > gold_each(world)) return false;
    if (!guard_with(world, int(hero.character.header.merc_type), merc_level(world, hero), "Holy Freeze")) return false;
    const auto worn = std::ranges::find(hero.character.merc_items, slot, &Item::slot);
    const bool bare = worn == hero.character.merc_items.end();
    if (!bare && (kept(*worn) || world.by_hand.has(*worn) || life_stolen(*worn) > life_stolen(item))) return false;
    const int worth = shelter_of(world, item);
    if (!bare && worth * 10 <= shelter_of(world, *worn) * 11) return false;
    if (std::ranges::any_of(hero.character.items, [&](const Item& other) {
            return other.id != item.id && stored(other) && other.identified && !other.runeword && !kept(other) && !world.by_hand.has(other) && armour_slot(world, other) == slot
                && (shelter_of(world, other) > worth || (shelter_of(world, other) == worth && other.id < item.id)) && !improves(world, other) && !base_wanted(world, other); })) return false;
    return !improves(world, item) && !base_wanted(world, item) && !prize_base(world, item);
}

// Whether the item, filled, is a runeword the acting hero would put on, or its mercenary could.
bool fits(const World& world, const Item& item, const Word& word) {
    if (!plain_base(item) || world.by_hand.has(item) || (&word == &kHonor && !heavy_enough(world, item))) return false;
    auto made = made_of(world, item, word);
    if (!made.runeword) return false;
    if (item.location == place::kStored && item.panel == panel::kStash) made.id = kElsewhere;       // only the bags' go on: as a shop's
    const auto& hero = *world.actor;
    if (word.role != Role::mercenary) {
        const bool paladin = hero.character.character_class == d2d::d2s::kPaladin;
        return !(word.role == Role::caster && paladin && !is_shield(world, item)) && improves(world, made);
    }
    // A polearm in a guard's hand: nobody else's weapon hand takes one.
    return guard_takes(world, hero, made);
}

// The base the acting hero has for it already, for a mercenary the strongest; nullptr none.
const Item* base_held(const World& world, const Word& word) {
    const Item* best = nullptr;
    for (const auto& item : world.actor->character.items) {
        if (!stored(item) || !fits(world, item, word)) continue;
        if (word.role != Role::mercenary) return &item;
        if (!best || strength_of(world, item) > strength_of(world, *best)) best = &item;
    }
    return best;
}

// Whether the leader's Insight waits on its Sol alone, or on others too: the polearm's there.
bool polearm_ready(const World& world) { return due(world, world.lead(), kInsight) && prepared(world, world.lead(), kInsight); }

// Ort, Thul and Amn: three of each make the next, and three Amn a Sol.
bool on_the_way_to_sol(std::string_view code) { return code == "r09" || code == "r10" || code == "r11"; }

// `item` with the sockets Larzuk would give it, by its kind and item level, and the word's runes in those; no runeword
// when it isn't for him or they aren't as many.
Item larzuks(const World& world, const Item& item, const Word& word) {
    if ((item.quality != 2 && item.quality != 3) || world.by_hand.has(item) || !item.identified || item.runeword || !d2d::rules::socketable(world.game_data->rules, item)) return {};
    return made_of(world, d2d::rules::socket_item(world.game_data->rules, item), word);
}

// Whether the leader has a polearm of four empty sockets, for the guard it has or will hire.
bool four_sockets(const World& world) {
    const auto& lead = world.lead();
    return std::ranges::any_of(lead.character.items, [&](const Item& item) {
        return stored(item) && plain_base(item) && !world.by_hand.has(item) && item.sockets == length(kInsight) && guard_takes(world, lead, made_of(world, item, kInsight)); });
}

// What the leader wants Larzuk's sockets for: Insight's polearm first, everyone's mana; nullptr nothing.
const Word* larzuk_word(const World& world) {
    const auto& lead = world.lead();
    if (!lead.autopiloted) return nullptr;
    if (due(world, lead, kInsight) && !four_sockets(world)) return &kInsight;
    if (world.actor != &lead || world.players.size() > 1) return nullptr;
    // A lone caster's Spirit: 12 of 13 lone heroes in Hell had Nightmare's reward unspent (saves, 2026-12-28), one of them a
    // Sorceress with its four runes put by and no sword of four sockets.
    for (const auto* word : { &kHonor, &kSpirit })
        if (due(world, lead, *word) && !base_held(world, *word)) return word;
    return nullptr;
}

// Whether Larzuk would make the base the leader wants of it. Not a weapon for its own hands that no smith can mend.
bool for_larzuk(const World& world, const Item& item) {
    const auto* const word = larzuk_word(world);
    if (!word || (word != &kInsight && item.ethereal) || (word == &kHonor && !heavy_enough(world, item))) return false;
    auto made = larzuks(world, item, *word);
    if (!made.runeword) return false;
    if (word == &kInsight) return guard_takes(world, world.lead(), made);
    if (word == &kSpirit && world.lead().character.character_class == d2d::d2s::kPaladin && !is_shield(world, item)) return false;
    if (item.location != place::kStored || item.panel != panel::kInventory) made.id = kElsewhere;
    return improves(world, made);
}

// Which of two for_larzuk takes is the better.
float larzuks_worth(const World& world, const Item& item) {
    const auto* const word = larzuk_word(world);
    return word && word != &kInsight ? gear_score(world, world.lead(), larzuks(world, item, *word)) : float(strength_of(world, item));
}

// Whether the leader looks for a polearm to take to Larzuk: he owes it sockets, here or a difficulty down, or will soon.
// Alone not before he does: a poleaxe for him and one for a dead guard filled 24 of a Sorceress's 40 cells all through
// Act 4, and she left town with five mana potions, not 21.
bool polearm_sought(const World& world) {
    const auto& lead = world.lead();
    const int difficulty = lead.character.header.active_difficulty();
    constexpr int kFromAct = 3;                     // the fourth: item levels are high enough
    const auto& siege = lead.character.header.quests[std::size_t(std::clamp(difficulty, 0, 2))];
    const bool soon = world.players.size() > 1 && world.act() >= kFromAct && !d2d::rules::quest::bit(siege, d2d::rules::SiegeQuest::kQuest, 0);
    return sockets_waiting(world, difficulty) || sockets_waiting(world, difficulty - 1) || (soon && lead.autopiloted && due(world, lead, kInsight) && !four_sockets(world));
}

int runes_wanted(const World& world, std::string_view code) {
    int wanted = 0;
    const bool for_sol = on_the_way_to_sol(code) && sol_sought(world);       // Insight before the casters' Spirits
    for (const auto& word : kWords) {
        if (for_sol && word.role == Role::caster) continue;
        const auto uses = std::ranges::count(word.runes, code);
        if (uses == 0) continue;
        for (const auto& hero : world.players)
            if (in_party(*hero) && due(world, *hero, word)) wanted += int(uses) * copies(world, *hero, word);
    }
    return wanted;
}

}  // namespace

bool sol_sought(const World& world) {
    return world.lead().character.header.active_difficulty() > 0 && polearm_ready(world) && held_runes(world).at("r12") == 0;
}

namespace {

bool has_guard(const World& world) {
    const auto& header = world.lead().character.header;
    return header.merc_seed != 0 && guard_with(world, int(header.merc_type), merc_level(world, world.lead()), {});
}

// Insight not in his hand yet, or its polearm.
bool insight_carried(const World& world) {
    const auto& lead = world.lead();
    const auto made = sample_of(world, kInsight, kInsight.sample);
    if (!made.runeword) return false;
    return four_sockets(world) || std::ranges::any_of(lead.character.items, [&](const Item& item) { return stored(item) && item.runeword && item.runeword_id == made.runeword_id; });
}

}  // namespace

bool guard_for_insight(const World& world) {
    const auto& lead = world.lead();
    return holds_insight(world, lead) || (lead.autopiloted && !lead.companion.hired && has_guard(world) && insight_carried(world));
}

bool polearm_lacks_guard(const World& world) {
    const auto& lead = world.lead();
    return lead.autopiloted && !lead.companion.hired && !holds_insight(world, lead) && !has_guard(world) && insight_carried(world);
}

bool insight_runes_short(const World& world) {
    if (!polearm_ready(world)) return false;
    const auto held = held_runes(world);
    return std::ranges::any_of(kInsight.runes, [&](std::string_view rune) { return !rune.empty() && held.at(rune) == 0; });
}

bool spirit_runes_short(const World& world) {
    const auto held = held_runes(world);
    return std::ranges::any_of(world.players, [&](const auto& hero) { return in_party(*hero) && due(world, *hero, kSpirit); })
        && std::ranges::any_of(kSpirit.runes, [&](std::string_view rune) { return !rune.empty() && held.at(rune) == 0; });
}

bool insight_low_runes_short(const World& world) {
    if (!polearm_ready(world)) return false;
    const auto held = held_runes(world);
    return std::ranges::any_of(kInsight.runes, [&](std::string_view rune) { return !rune.empty() && rune != "r12" && held.at(rune) == 0; });
}

// Qual-Kehk gives a Ral, an Ort and a Tal for the prisoners. Heroes alone had just those, the Ral and the Tal put by for
// their guard's Insight, and went through Nightmare without a shield: 7 of 14 (2026-12-27).
bool pledge_low_runes_short(const World& world) {
    const auto ready = claims(world);
    const auto pledged = std::ranges::count_if(ready, [](const Claim& claim) { return claim.word == &kPledge; });
    const auto held = held_runes(world);
    if (held.at("r09") <= pledged) return false;
    const int kept = due(world, world.lead(), kInsight) ? 1 : 0;
    if (held.at("r08") - kept > pledged && held.at("r07") - kept > pledged) return false;
    return std::ranges::any_of(world.players, [&](const auto& hero) {
        return in_party(*hero) && due(world, *hero, kPledge) && std::ranges::none_of(ready, [&](const Claim& claim) { return claim.hero == hero.get() && claim.word == &kPledge; }); });
}

bool sockets_waiting(const World& world, int difficulty) {
    const auto& lead = world.lead();
    return difficulty >= 0 && difficulty <= 2 && larzuk_word(world)
        && d2d::rules::quest::bit(lead.character.header.quests[std::size_t(difficulty)], d2d::rules::SiegeQuest::kQuest, 1);
}

bool shield_base_short(const World& world) {
    return std::ranges::any_of(claims(world), [&](const Claim& claim) {
        const auto& [hero, word] = claim;
        if ((word->role != Role::shield && word->role != Role::melee_shield) || prepared(world, *hero, *word)) return false;
        const auto& character = hero->character;
        const int cls = character.header.cls;
        const auto made = sample_of(world, *word, word->role == Role::shield ? "lrg" : "sml");       // the lightest Fara sells
        const auto worn_by = d2d::game::wearer(*world.game_data, cls, character.items, character.stats);
        return made.runeword && d2d::rules::can_wear(world.game_data->rules, made, body::kLeftArm, worn_by, d2d::game::required_level(*world.game_data, made, cls)); });
}

int socketing_base(const World& world) {
    const Item* best = nullptr;
    for (const auto& item : world.lead().character.items)
        if (item.location == place::kStored && item.panel == panel::kInventory && for_larzuk(world, item) && (!best || larzuks_worth(world, item) > larzuks_worth(world, *best))) best = &item;
    return best ? best->id : -1;
}

bool rune_kept(const World& world, std::string_view code) {
    if (on_the_way_to_sol(code) && sol_sought(world)) return true;
    const int wanted = runes_wanted(world, code);
    if (wanted == 0) return false;
    const auto held = held_runes(world);
    return held.at(code) <= wanted;
}

int rune_spare(const World& world, std::string_view code) {
    int held = 0;
    for (const auto& hero : world.players)
        if (in_party(*hero))
            held += int(std::ranges::count_if(hero->character.items, [&](const Item& item) { return item.code == code && stored(item); }));
    const int spare = held - runes_wanted(world, code);
    return loot_filter().reserves(code) ? std::min(spare, 0) : spare;
}

int stealth_runes_short(const World& world) {
    const auto& stealth = kWords[0];
    const int wanted = int(std::ranges::count_if(world.players, [&](const auto& hero) { return in_party(*hero) && due(world, *hero, stealth); }));
    const auto held = held_runes(world);
    return std::max(0, wanted - held.at(stealth.runes[0])) + std::max(0, wanted - held.at(stealth.runes[1]));
}

bool waits_for_honor(const World& world, const Item& item) {
    if (world.actor != &world.lead() || !due(world, world.lead(), kHonor)) return false;
    if (const auto* held = base_held(world, kHonor)) return held->id == item.id;
    return larzuk_word(world) == &kHonor && polearm_sought(world) && for_larzuk(world, item);
}

bool polearm_wanted(const World& world, const Item& item) {
    if (const auto* word = larzuk_word(world); word && word != &kInsight && for_larzuk(world, item) && base_wanted(world, item)) return true;
    return world.actor == &world.lead() && !polearm_ready(world) && (for_larzuk(world, item) || (item.sockets == length(kInsight) && fits(world, item, kInsight))) && base_wanted(world, item);
}

bool base_wanted(const World& world, const Item& item) {
    if (world.actor == &world.lead() && for_larzuk(world, item) && polearm_sought(world)) {
        const int held = socketing_base(world);
        const auto best = std::ranges::find(world.lead().character.items, held, &Item::id);
        return held < 0 || held == item.id || larzuks_worth(world, item) > larzuks_worth(world, *best);
    }
    if (!plain_base(item)) return false;
    return std::ranges::any_of(kWords, [&](const Word& word) {
        if (item.sockets != length(word) || !due(world, *world.actor, word) || !fits(world, item, word)) return false;
        const auto* held = base_held(world, word);
        return !held || held->id == item.id || (word.role == Role::mercenary && strength_of(world, item) > strength_of(world, *held)); });
}

namespace {

enum class Prize { none, polearm, armor, shield, weapon };

Prize prize_kind(const World& world, const Item& item) {
    const auto& tables = world.game_data->rules;
    const auto* info = d2d::rules::info_of(tables, item);
    const auto base = tables.item_base.find(item.code);
    if (!info || info->kind == 0 || base == tables.item_base.end() || base->second.ultracode != item.code || base->second.normcode == item.code) return Prize::none;
    if (!item.identified || item.runeword || !item.socketed_items.empty() || (item.quality != 2 && item.quality != 3)) return Prize::none;
    const auto holes = [&](std::initializer_list<int> wanted) { return item.sockets == 0 || std::ranges::contains(wanted, item.sockets); };
    if (d2d::rules::type_is(tables, info->type, "pole")) return item.sockets == 4 || (item.ethereal && item.sockets == 0) ? Prize::polearm : Prize::none;
    constexpr int kLight = 103;                     // an Archon Plate's strength: the heavier plates want 118 to 232
    if (d2d::rules::type_is(tables, info->type, "tors")) return info->req_str <= kLight && holes({ 3, 4 }) ? Prize::armor : Prize::none;
    if (item.code == "uit" || d2d::rules::type_is(tables, info->type, "ashd")) return holes({ 4 }) ? Prize::shield : Prize::none;      // a Monarch
    return (item.code == "7cr" || item.code == "7wa") && holes({ 5, 6 }) ? Prize::weapon : Prize::none;                   // Phase Blade, Berserker Axe
}

// Among those of a kind: holes it has already count a quarter more than ones Larzuk would have to make.
int prize_worth(const World& world, const Item& item, Prize kind) {
    const auto base = world.game_data->rules.item_base.find(item.code);
    int worth = kind == Prize::polearm ? strength_of(world, item) : kind == Prize::weapon ? base->second.max_1h * (item.ethereal ? 3 : 2) / 2 : item.defense;
    for (const auto& prop : item.props)             // a Paladin's shield has them unasked
        if (prop.stat == d2d::d2s::kFireResist || prop.stat == d2d::d2s::kColdResist || prop.stat == d2d::d2s::kLightningResist || prop.stat == d2d::d2s::kPoisonResist) worth += prop.value * 2;
    return item.sockets > 0 ? worth * 5 / 4 : worth;
}

}  // namespace

// Runes for what they're wanted for (Infinity, Enigma, Fortitude) come once in hundreds of hours, but so do these, and
// they went to a smith for the gold. One of each kind: a stash is 48 cells, a polearm 8.
bool prize_base(const World& world, const Item& item) {
    const auto& lead = world.lead();
    if (!lead.autopiloted || !lead.character.expansion || item.location == place::kEquipped) return false;
    const auto kind = prize_kind(world, item);
    if (kind == Prize::none) return false;
    if (shares_out(world)) return true;             // there's room for them all
    const int worth = prize_worth(world, item, kind);
    return std::ranges::none_of(lead.character.items, [&](const Item& other) {
        if (other.id == item.id || !stored(other) || prize_kind(world, other) != kind) return false;
        const int theirs = prize_worth(world, other, kind);
        return theirs > worth || (theirs == worth && (item.location != place::kStored || other.id < item.id)); });
}

int base_purchase(const World& world, const d2d::rules::Store& store, std::int64_t budget) {
    if (store.npc < 0 || store.gamble || world.actor->held) return -1;
    constexpr std::int64_t kAheadShare = 10;                      // of the budget, for a base without its runes yet
    const auto ready = claims(world);
    // With the runes there, half of what the caller holds back for potions (eight times the level squared) may go too.
    const auto level = world.actor->character.stats.get(d2d::d2s::kLevel);
    const std::int64_t dearest = budget + level * level * 4;
    int best = -1;
    std::int64_t best_price = dearest + 1;
    for (const auto& word : kWords) {
        if (!due(world, *world.actor, word) || base_held(world, word)) continue;
        const bool whole = std::ranges::any_of(ready, [&](const Claim& claim) { return claim.hero == world.actor && claim.word == &word; });
        for (const auto& tab : store.tabs)
            for (const auto& item : tab) {
                if (item.sockets != length(word) || !fits(world, item, word) || !potions_in_way(world, item)) continue;
                const std::int64_t price = d2d::rules::item_price(world.game_data->rules, item, store.npc_id, false, store.header, store.reduced);
                if (price <= 0 || price >= best_price || (!whole && price * kAheadShare > budget)) continue;
                best = item.id;
                best_price = price;
            }
    }
    return best;
}

int guard_purchase(const World& world, const d2d::rules::Store& store, std::int64_t budget) {
    const auto& hero = *world.actor;
    if (store.npc < 0 || store.gamble || hero.held) return -1;
    if (!guard_fallen(world, hero) && (!hero.merc || !guard_with(world, int(hero.character.header.merc_type), hero.merc_st.level, {}))) return -1;
    // One on its way already (arm_mercenary), then only one a good deal stronger.
    if (std::ranges::any_of(hero.character.items, [&](const Item& item) { return stored(item) && item.panel == panel::kInventory && guard_weapon(world, item); })) return -1;
    const auto worn = std::ranges::find(hero.character.merc_items, int(body::kRightArm), &Item::slot);
    int best = -1, most = worn == hero.character.merc_items.end() ? 0 : strength_of(world, *worn) * 5 / 4;
    for (const auto& tab : store.tabs)
        for (const auto& item : tab) {
            if (strength_of(world, item) <= most || !guard_weapon(world, item) || room_in(world, panel::kInventory, item).first < 0) continue;
            const std::int64_t price = d2d::rules::item_price(world.game_data->rules, item, store.npc_id, false, store.header, store.reduced);
            if (price <= 0 || price > budget) continue;
            best = item.id;
            most = strength_of(world, item);
        }
    return best;
}

int guard_armour_purchase(const World& world, const d2d::rules::Store& store, std::int64_t budget) {
    const auto& hero = *world.actor;
    if (store.npc < 0 || store.gamble || hero.held) return -1;
    if (std::ranges::any_of(hero.character.items, [&](const Item& item) { return stored(item) && item.panel == panel::kInventory && guard_armour(world, item); })) return -1;
    int best = -1, most = 0;
    for (const auto& tab : store.tabs)
        for (const auto& item : tab) {
            const int slot = armour_slot(world, item);
            if (slot == 0) continue;
            const auto worn = std::ranges::find(hero.character.merc_items, slot, &Item::slot);
            const int gain = shelter_of(world, item) - (worn == hero.character.merc_items.end() ? 0 : shelter_of(world, *worn) * 5 / 4);
            if (gain <= most || !guard_armour(world, item) || room_in(world, panel::kInventory, item).first < 0) continue;
            const std::int64_t price = d2d::rules::item_price(world.game_data->rules, item, store.npc_id, false, store.header, store.reduced);
            if (price <= 0 || price > budget) continue;
            best = item.id;
            most = gain;
        }
    return best;
}

std::vector<d2d::game::Command> make_word(World& world) {
    namespace cmd = d2d::game::cmd;
    auto& hero = *world.actor;
    if (hero.held || !d2d::game::in_town(world.level)) return {};
    for (const auto& claim : claims(world)) {
        if (claim.hero != &hero) continue;
        const auto& word = *claim.word;
        const auto* const chosen = base_held(world, word);
        if (!chosen) continue;
        const auto base = std::ranges::find(hero.character.items, chosen->id, &Item::id);
        if (base->panel != panel::kInventory) {
            const auto [column, row] = room_in(world, panel::kInventory, *base);
            if (column < 0) continue;
            base->panel = panel::kInventory;
            base->column = column;
            base->row = row;
        }
        const int base_id = base->id;
        std::vector<int> set;
        const auto usable = [&](const Item& item, std::string_view code) { return item.code == code && stored(item) && !std::ranges::contains(set, item.id); };
        for (const auto rune : word.runes) {
            if (rune.empty()) break;
            // Its own bags first, then whoever has one, the leader's stash too: they're in town together.
            Item* found = nullptr;
            std::vector<Item>* from = nullptr;
            for (const bool own : { true, false })
                for (const auto& other : world.players) {
                    if (found || (other.get() == &hero) != own || !in_party(*other) || !world.here(*other)) continue;
                    const auto held = std::ranges::find_if(other->character.items, [&](const Item& item) { return usable(item, rune); });
                    if (held != other->character.items.end()) { found = &*held; from = &other->character.items; }
                }
            if (!found) break;
            if (found->id < 0) return {};                   // the Cube's just made it: its id comes with the next tick (World::item_ids)
            const int rune_id = found->id;
            if (from != &hero.character.items || found->panel != panel::kInventory) {
                const auto [column, row] = room_in(world, panel::kInventory, *found);
                if (column < 0) {
                    // Full bags kept a Paladin's Tir in his stash, and the word it was the last rune of unmade: another
                    // thing of its size there instead, or a healing or mana potion: a shield waited beside bags full of those.
                    const auto gives_way = [&](bool potion) {
                        return std::ranges::find_if(hero.character.items, [&](const Item& item) {
                            if (item.location != place::kStored || item.panel != panel::kInventory) return false;
                            if (potion) return item.code.starts_with("hp") || item.code.starts_with("mp");
                            return d2d::rules::item_size(world.game_data->rules, item.code) == std::pair{ 1, 1 } && fate_of(world, item) == ItemFate::stash
                                && std::ranges::none_of(word.runes, [&](std::string_view code) { return item.code == code; }); }); };
                    auto other = from != &hero.character.items ? hero.character.items.end() : gives_way(false);
                    if (other == hero.character.items.end() && from == &hero.character.items) other = gives_way(true);
                    if (other == hero.character.items.end()) return {};
                    std::swap(other->panel, found->panel);
                    std::swap(other->column, found->column);
                    std::swap(other->row, found->row);
                    set.push_back(rune_id);
                    continue;
                }
                auto gift = std::move(*found);
                std::erase_if(*from, [&](const Item& item) { return &item == found; });
                gift.panel = panel::kInventory;
                gift.column = column;
                gift.row = row;
                hero.character.items.push_back(std::move(gift));
            }
            set.push_back(rune_id);
        }
        if (int(set.size()) != length(word)) continue;
        std::vector<d2d::game::Command> orders;
        for (const int rune : set) {
            orders.emplace_back(cmd::ToCursor{ rune });
            orders.emplace_back(cmd::Socket{ base_id });
        }
        return orders;
    }
    return {};
}

namespace {

// A caster alone whose guard is dead, and past paying for: Insight's mana is worth more than a shield to him. A Paladin
// of 46 with 250 gold carried it for a guard who cost 10,830, and drank what he earned, 319 potions in three hours.
bool holds_own_insight(const World& world) {
    const auto& lead = world.lead();
    const auto& stats = lead.character.stats;
    return world.players.size() < 2 && casts_spells(world, lead) && guard_fallen(world, lead)
        && stats.get(d2d::d2s::kGold) + stats.get(d2d::d2s::kGoldBank) < d2d::rules::merc_resurrect_cost(merc_level(world, lead));
}

}  // namespace

bool leech_helm(const World& world, const Item& item) { return !world.by_hand.has(item) && helm_for(world, item) != nullptr; }

bool for_mercenary(const World& world, const Item& item) {
    if (world.by_hand.has(item)) return false;
    if (item.runeword) {
        const auto& lead = world.lead();
        if (lead.companion.hired || !lead.autopiloted || holds_own_insight(world)) return false;
        const auto made = sample_of(world, kInsight, kInsight.sample);
        return &lead == world.actor && made.runeword && item.runeword_id == made.runeword_id
            && std::ranges::none_of(lead.character.merc_items, [&](const Item& worn) { return worn.slot == body::kRightArm && kept(worn); });
    }
    // Its life comes back by what it strikes: a helm for the life it steals, whoever found it.
    return helm_for(world, item) != nullptr || guard_weapon(world, item) || guard_armour(world, item);
}

std::vector<d2d::game::Command> arm_mercenary(World& world) {
    namespace cmd = d2d::game::cmd;
    auto& hero = *world.actor;
    if ((&hero != &world.lead() && !hero.offline_follower) || hero.held || !hero.merc || hero.merc->hit_points <= 0) return {};
    const auto wanted = [&](const Item& item) {
        return stored(item) && item.panel == panel::kInventory && !world.by_hand.has(item) && merc_slot_for(world, hero, item) > 0 && (item.runeword ? for_mercenary(world, item) : helm_for(world, item) == &hero || guard_weapon(world, item) || guard_armour(world, item));
    };
    if (const auto own = std::ranges::find_if(hero.character.items, wanted); own != hero.character.items.end())
        return { cmd::ToCursor{ own->id }, cmd::MercItem{ 0 } };
    if (!d2d::game::in_town(world.level)) return {};
    for (const auto& other : world.players) {
        if (other.get() == &hero || !other->offline_follower || !world.here(*other)) continue;
        auto& items = other->character.items;
        const auto found = std::ranges::find_if(items, wanted);
        if (found == items.end()) continue;
        const auto [column, row] = room_in(world, panel::kInventory, *found);
        if (column < 0) return {};
        auto gift = std::move(*found);
        items.erase(found);
        gift.column = column;
        gift.row = row;
        const int gift_id = gift.id;
        hero.character.items.push_back(std::move(gift));
        return { cmd::ToCursor{ gift_id }, cmd::MercItem{ 0 } };
    }
    return {};
}

int merc_level(const World& world, const Hero& hero) {
    const auto& header = hero.character.header;
    return d2d::rules::merc_stats(world.game_data->rules, header.expansion(), header.merc_type, header.merc_exp).level;
}

bool outfitted_here(const World& world, const World::Player& hero) {
    const auto insight = sample_of(world, kInsight, kInsight.sample);
    return std::ranges::all_of(hero.character.merc_items, [&](const Item& worn) {
        if (worn.slot == body::kHead) return life_stolen(worn) > 0;
        return cube_polearm(world, worn) || (worn.runeword && worn.runeword_id == insight.runeword_id) || (!kept(worn) && strength_of(world, worn) > 0); });
}

bool holds_insight(const World& world, const World::Player& hero) {
    const auto insight = sample_of(world, kInsight, kInsight.sample);
    return insight.runeword && std::ranges::any_of(hero.character.merc_items, [&](const Item& worn) { return worn.runeword && worn.runeword_id == insight.runeword_id; });
}

bool insight_first(const World& world) {
    const auto& lead = world.lead();
    return lead.autopiloted && lead.character.expansion && !lead.companion.hired && sample_of(world, kInsight, kInsight.sample).runeword && !holds_insight(world, lead);
}

bool weapon_waits(const World& world, int hire_id, std::uint32_t experience) {
    return std::ranges::any_of(world.actor->character.items, [&](const Item& item) {
        return stored(item) && item.panel == panel::kInventory && worth_arming(world, item) && guard_holds(world, hire_id, experience, item); });
}

bool mercenary_takes(const World& world, const World::Player& hero, const Item& item) { return merc_slot_for(world, hero, item) > 0; }

bool guard_with(const World& world, int hire_id, int level, std::string_view aura) {
    const auto* row = d2d::rules::hireling_row(world.game_data->rules, world.actor->character.header.expansion(), hire_id, level);
    return row && row->cls == kDesertGuard && (aura.empty() || std::ranges::any_of(row->skills, [&](const auto& skill) { return skill.name == aura; }));
}

}  // namespace d2d::autopilot
