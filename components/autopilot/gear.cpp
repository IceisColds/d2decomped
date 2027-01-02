// SPDX-License-Identifier: GPL-3.0-or-later
#include "gear.hpp"

#include "autopilot.hpp"
#include "charms.hpp"
#include "crafting.hpp"
#include "evaluation.hpp"
#include "fighter.hpp"
#include "route.hpp"
#include "runewords.hpp"
#include "surplus.hpp"

#include <character.hpp>
#include <combat.hpp>
#include <inventory.hpp>
#include <item_events.hpp>
#include <item_price.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <monster_ids.hpp>
#include <per_level.hpp>
#include <quests.hpp>
#include <wear.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace d2d::autopilot {

namespace {

using d2d::d2s::Item;
using d2d::game::World;
namespace place = d2d::d2s::item_location;
namespace panel = d2d::d2s::item_panel;
namespace body = d2d::d2s::body_location;
namespace stat = d2d::d2s;

// The smiths, by act.
constexpr std::array kSmiths{ d2d::rules::monster_ids::kCharsi, d2d::rules::monster_ids::kFara, d2d::rules::monster_ids::kHratli, d2d::rules::monster_ids::kHalbu,
                              d2d::rules::monster_ids::kLarzuk };

const d2d::rules::ItemInfo* info_of(const World& world, const Item& item) { return d2d::rules::info_of(world.game_data->rules, item); }

bool is_type(const World& world, const Item& item, std::string_view type) {
    const auto* info = info_of(world, item);
    return info && d2d::rules::type_is(world.game_data->rules, info->type, type);
}

const Item* worn_at(const World& world, int slot) {
    for (const auto& item : world.actor->character.items)
        if (item.location == place::kEquipped && item.slot == slot) return &item;
    return nullptr;
}

bool is_quest_item(const World& world, const Item& item) {
    const auto base = world.game_data->rules.item_base.find(item.code);
    return base != world.game_data->rules.item_base.end() && base->second.quest > 0;
}

// Weapons the class's attacks (attacks_of) go with.
int points_in(const World& world, const World::Player& hero, int character_class, const char* name) {
    if (hero.character.character_class != character_class) return 0;
    const auto& skills = world.game_data->skills;
    const auto& ids = skills.class_ids[std::size_t(character_class)];
    const auto row = skills.by_name.find(name);
    const auto index = row == skills.by_name.end() ? ids.end() : std::ranges::find(ids, row->second);
    return index == ids.end() ? 0 : int(hero.character.stats.skills[std::size_t(index - ids.begin())]);
}

bool has_point(const World& world, const World::Player& hero, int character_class, const char* name) { return points_in(world, hero, character_class, name) > 0; }

constexpr int kMeditation = 120;                 // Skills.txt's row

// Insight's mana.
bool meditates(const Item& item) {
    return item.runeword && std::ranges::any_of(item.props, [](const auto& prop) { return prop.stat == d2d::rules::kStatItemAura && prop.param == kMeditation; });
}

bool suits_class(const World& world, const Item& item) {
    const auto* info = info_of(world, item);
    if (!info || info->kind != 2) return true;
    const int cls = world.actor->character.character_class;
    if (is_type(world, item, "miss") || is_type(world, item, "tpot")) return false;             // bows, crossbows, throwing potions
    // Her javelins wear away in the hand, one a break. Empty-handed any blade will do till there are more: one with
    // none, and 21 gold, fought four hours with her fists.
    if (cls == d2d::d2s::kAmazon) return is_type(world, item, "jave") || is_type(world, item, "spea") || (unarmed(world) && !is_type(world, item, "thro"));
    if (is_type(world, item, "thro") && !is_type(world, item, "mele")) return false;
    if (fills_both(world, *world.actor) && info->two_handed) return false;
    if (cls == d2d::d2s::kPaladin && info->two_handed && !meditates(item)) return false;          // the shield hand stays for Holy Shield
    return true;
}

// A +1 to one skill is its own class's alone. Counted for all, a Barbarian took wands for 3,450 gold and struck with them.
bool may_learn(const World& world, int character_class, int skill) {
    return std::ranges::contains(world.game_data->skills.class_ids[std::size_t(character_class)], skill);
}

// A percent of magic find. A drop rolls with its killer's own (Loot::finds), so a party's belongs on those who make the
// kills: of 73 act bosses the Paladin killed 37, the Sorceress 19, the Amazon 11, the Necromancer and the Barbarian 6.
// Six groups of games: 7% behind an act boss's kill and 6 behind a unique's, not 0.5 and 3, and no more deaths.
float find_worth(const World& world, const World::Player& hero) {
    const int character_class = hero.character.character_class;
    if (world.players.size() < 2 || character_class == d2d::d2s::kAmazon) return 0.3f;
    return makes_kills(character_class) ? 1.f : 0.1f;
}

// Whether the best attack he has learned is of that element: MonStats' resistances' order, fire 2 to poison 5.
bool strikes_with(const World& world, const World::Player& hero, int resist) {
    const int character_class = hero.character.character_class;
    const auto& attacks = attacks_of(character_class);
    const auto best = std::ranges::find_if(attacks, [&](const Attack& attack) { return has_point(world, hero, character_class, attack.name.data()); });
    return best != attacks.end() && best->resist == resist;
}

// The difficulty whose elements the hero has met, or meets next: the one after a Baal it has killed, or after one it was
// last in Act 4 or 5 of. Two parties in Nightmare went back to Normal for a shield's runes, found the shield worth less
// there than what was worn, and went to and fro for the rest of the game.
int furthest_harm(const World::Player& hero) {
    const auto& header = hero.character.header;
    int furthest = 0;
    for (std::size_t done = 0; done < header.difficulty.size(); ++done) {
        const int act = header.difficulty[done] & 0x7f;
        if (act == 3 || act == 4 || d2d::rules::quest::bit(header.quests[done], d2d::rules::EveQuest::kQuest, 0)) furthest = int(done) + 1;
    }
    return furthest;
}

float prop_score(const World& world, const World::Player& hero, const d2d::d2s::ItemProp& prop, bool caster) {
    const int cls = hero.character.character_class;
    const auto& stats = hero.character.stats;
    // So much a level is worth what it comes to at his. For nothing, a Harlequin Crest's 12 life and mana for every eight
    // levels, and a Stone of Jordan's quarter more mana, ranked those among magic ones.
    const auto rows = d2d::rules::per_level_rows();
    if (const auto row = std::ranges::find(rows, prop.stat, &d2d::rules::PerLevelRow::source); row != rows.end())
        return prop_score(world, hero, { .stat = row->target, .param = prop.param, .value = int(prop.value * stats.get(d2d::d2s::kLevel) >> row->shift) }, caster);
    if (prop.stat == stat::kMaxLifePercent || prop.stat == stat::kMaxManaPercent) {
        const int whole = prop.stat == stat::kMaxLifePercent ? stat::kMaxLife : stat::kMaxMana;
        return prop_score(world, hero, { .stat = whole, .param = prop.param, .value = int(prop.value * (stats.get(whole) >> 8) / 100) }, caster);
    }
    const float value = float(prop.value);
    // The penalty grows 40, then 60 more points with the difficulty, and the elements with it.
    // Acts 4 and 5 (Diablo's fire and lightning, Baal's) count as the next difficulty's: in
    // Normal's Act 4 the party went to Diablo with next to no resistance and died in seconds.
    static constexpr float kResistWorth[] = { 0.6f, 1.1f, 1.8f };
    const int late = world.level && d2d::rules::level_ids::act_of(world.level->id) >= 3 ? 1 : 0;
    const float resist = kResistWorth[std::size_t(std::clamp(std::max(hero.character.header.active_difficulty() + late, furthest_harm(hero)), 0, 2))];
    switch (prop.stat) {
    case stat::kStr: return value * 0.6f;
    case stat::kDex: return value * 0.6f;
    case stat::kVit: return value * 2.f;
    case stat::kEne: return value * (caster ? 1.f : 0.4f);
    case stat::kMaxLife: return value;
    case stat::kMaxMana: return value * (caster ? 0.8f : 0.4f);
    case stat::kManaRecoveryBonus: return value * (caster ? 0.25f : 0.1f);
    case stat::kHitPointRegeneration: return value * 0.8f;
    case stat::kToHit: return caster ? 0.f : value * 0.08f;
    case stat::kToBlock: return value * 0.4f;
    case stat::kMinDamage: case stat::kMaxDamage: return caster ? 0.f : value * 1.5f;
    // Grief's: on both ends of the blow. For nothing, a level 90 Barbarian put a wand of lightning in its place (2026-12-28).
    case stat::kNormalDamage: return caster ? 0.f : value * 3.f;
    case stat::kNormalDamageReduction: return value;
    case stat::kMagicDamageReduction: return value;
    case stat::kDamageResist: return value * 2.f;
    case stat::kFireResist: case stat::kLightningResist: case stat::kColdResist: return value * resist;
    case stat::kPoisonResist: return value * resist * 0.5f;
    case stat::kFireMaxDamage: case stat::kLightningMaxDamage: case stat::kColdMaxDamage: case stat::kMagicMaxDamage: return caster ? 0.f : value * 0.4f;
    case stat::kLifeDrainMinDamage: return caster ? 0.f : value * 5.f;
    case stat::kManaDrainMinDamage: return caster ? 0.f : value * 3.f;
    case stat::kGoldFind: return value * 0.05f;
    case stat::kMagicFind: return value * find_worth(world, hero);
    case stat::kFasterAttackRate: return caster ? 0.f : value * 0.6f;
    case stat::kFasterMoveVelocity: return value * 0.8f;
    case stat::kFasterGetHitRate: return value * 0.5f;
    case stat::kFasterBlockRate: return value * 0.3f;
    case stat::kFasterCastRate: return value * (caster ? 1.2f : 0.1f);
    case stat::kAllSkills: return value * 35.f;
    case 83: return prop.param == cls ? value * 35.f : 0.f;                    // item_addclassskills
    case 188: return prop.param / 8 == cls ? value * 12.f : 0.f;   // item_addskill_tab
    case stat::kSingleSkill: return may_learn(world, cls, prop.param) ? value * 5.f : 0.f;
    case stat::kCrushingBlow: return caster ? 0.f : value * 1.2f;
    case stat::kDeadlyStrike: return caster ? 0.f : value;
    case d2d::rules::kStatItemAura: return caster && prop.param == kMeditation ? 75.f + value * 6.f : 0.f;       // 300% mana recovery and 25 a level
    // Each percent more of his own element's damage, or off what resists it: a skill level, 35, is about a tenth more.
    case stat::kPassiveFireMastery: case stat::kPassiveFirePierce: return strikes_with(world, hero, 2) ? value * 3.f : 0.f;
    case stat::kPassiveLightningMastery: case stat::kPassiveLightningPierce: return strikes_with(world, hero, 3) ? value * 3.f : 0.f;
    case stat::kPassiveColdMastery: case stat::kPassiveColdPierce: return strikes_with(world, hero, 4) ? value * 3.f : 0.f;
    case stat::kPassivePoisonMastery: case stat::kPassivePoisonPierce: return strikes_with(world, hero, 5) ? value * 3.f : 0.f;
    case stat::kAbsorbFirePercent: case stat::kAbsorbFire: case stat::kAbsorbLightningPercent: case stat::kAbsorbLightning:
    case stat::kAbsorbColdPercent: case stat::kAbsorbCold: return value;
    case stat::kCannotBeFrozen: return caster ? 12.f : 50.f;                  // chilled among them it strikes at half speed
    default: return 0.f;
    }
}

// The slot the bag item would go in, 0 none.
int slot_for(const World& world, const Item& item) {
    const auto& lead = *world.actor;
    const auto& character = lead.character;
    const int cls = character.header.cls;
    const auto worn_by = d2d::game::wearer(*world.game_data, cls, character.items, character.stats);
    const int needed = d2d::game::required_level(*world.game_data, item, cls);
    for (int slot = body::kFirst; slot <= body::kLast; ++slot)
        if (d2d::rules::can_wear(world.game_data->rules, item, slot, worn_by, needed)) return slot;
    return 0;
}

// The best javelins in the acting hero's bags.
const Item* spare_stack(const World& world) {
    const Item* best = nullptr;
    for (const auto& item : world.actor->character.items)
        if (item.location == place::kStored && item.panel == panel::kInventory && item.identified && is_type(world, item, "jave") && slot_for(world, item) != 0
            && (!best || gear_score(world, item) > gear_score(world, *best))) best = &item;
    return best;
}

// Javelins one who throws them has too few left of, by `part` of the whole stack.
bool stack_low(const World& world, const Item& item, int part) {
    return throws_javelins(world, *world.actor) && is_type(world, item, "jave") && item.quantity * part <= d2d::rules::stack_most(world.game_data->rules, item);
}

// How much better `item` is than what it takes the place of; 0 or less: not.
float gain_of(const World& world, const Item& item) {
    const auto* info = info_of(world, item);
    if (!info || !item.identified || is_quest_item(world, item) || !suits_class(world, item)) return 0.f;
    int slot = slot_for(world, item);
    if (slot == 0) return 0.f;
    if ((item.runeword && for_mercenary(world, item)) || prize_base(world, item)) return 0.f;
    const float score = gear_score(world, item);
    const auto score_at = [&](int worn_slot) {
        const auto* worn = worn_at(world, worn_slot);
        return worn ? gear_score(world, *worn) + 1.f : 0.f;
    };
    float now = score_at(slot);
    if (slot == body::kRightRing || slot == body::kLeftRing) now = std::min(score_at(body::kRightRing), score_at(body::kLeftRing));
    else if (slot == body::kRightArm || slot == body::kLeftArm) {
        // A weapon for the weapon hand, a shield for the other.
        const bool weapon = info->kind == 2;
        const Item* right = worn_at(world, body::kRightArm);
        const Item* left = worn_at(world, body::kLeftArm);
        now = 0;
        if (fills_both(world, *world.actor)) {
            // A weapon for each hand: a shield only while the other one's empty.
            const auto is_weapon = [&](const Item* hand) { return hand && info_of(world, *hand) && info_of(world, *hand)->kind == 2; };
            if (!weapon && left) return 0.f;
            if (weapon && is_weapon(right) && is_weapon(left)) now = std::min(gear_score(world, *right), gear_score(world, *left)) + 1.f;
            else if (weapon && is_weapon(right) && info_of(world, *right)->two_handed) now = gear_score(world, *right) / 2.f;
            return now == 0 && score > 0 ? score + 1.f : score - now * 1.05f;
        }
        // A shield is no weapon: not in place of the only one, however worn.
        if (!weapon && right && info_of(world, *right) && info_of(world, *right)->two_handed) return 0.f;
        for (const Item* hand : { right, left }) {
            if (!hand) continue;
            const auto* held = info_of(world, *hand);
            const bool same = held && (held->kind == 2) == weapon;
            if (same || info->two_handed || (held && held->two_handed)) now += gear_score(world, *hand) + 1.f;
        }
    }
    // Even plain equipment can fill an empty slot. Keep the upgrade margin for swaps.
    return now == 0 && score > 0 ? score + 1.f : score - now * 1.05f;
}

}  // namespace

bool unarmed(const World& world) {
    const auto holds = [&](int slot) {
        const auto* held = worn_at(world, slot);
        const auto* info = held ? info_of(world, *held) : nullptr;
        return info && info->kind == 2 && (held->max_durability <= 0 || held->durability > 0);
    };
    return !holds(body::kRightArm) && !holds(body::kLeftArm);
}

// Too poor for potions and a smith both, at any level. A hero alone who is stays so: worn gear, fights lost, the
// last gold for potions, and at 13 it had 21 gold and nothing whole.
bool penniless(const World& world) {
    constexpr std::int64_t kPurse = 100;            // a level
    const auto& stats = world.actor->character.stats;
    return stats.get(d2d::d2s::kGold) + stats.get(d2d::d2s::kGoldBank) < stats.get(d2d::d2s::kLevel) * kPurse;
}

bool has_portal(const World& world) {
    return std::ranges::any_of(world.actor->character.items, [](const Item& item) { return item.code == "tsc" || (item.code == "tbk" && item.quantity > 0); });
}

bool throws_javelins(const World& world, const World::Player& hero) { return has_point(world, hero, d2d::d2s::kAmazon, "Lightning Fury"); }

bool swings_both(const World& world, const World::Player& hero) { return has_point(world, hero, d2d::d2s::kBarbarian, "Double Swing"); }

// A singer strikes with neither, but each may be a Spirit.
bool fills_both(const World& world, const World::Player& hero) { return swings_both(world, hero) || sings(world, hero); }

int javelin_purchase(const World& world, const d2d::rules::Store& store, std::int64_t budget) {
    constexpr std::int64_t kSpareShare = 3;                        // of the budget: a spare is only that
    if (store.npc < 0 || store.gamble || world.actor->held || !throws_javelins(world, *world.actor) || spare_stack(world)) return -1;
    int best = -1;
    float best_score = 0.f;
    for (const auto& tab : store.tabs)
        for (const auto& item : tab) {
            if (!is_type(world, item, "jave") || slot_for(world, item) == 0 || room_in(world, panel::kInventory, item).first < 0) continue;
            const std::int64_t price = d2d::rules::item_price(world.game_data->rules, item, store.npc_id, false, store.header, store.reduced);
            const float score = gear_score(world, item);
            if (price <= 0 || price * kSpareShare > budget || score <= best_score) continue;
            best_score = score;
            best = item.id;
        }
    return best;
}

std::vector<d2d::game::Command> room_for_javelins(const World& world, const d2d::rules::Store& store) {
    const auto& hero = *world.actor;
    if (store.npc < 0 || store.gamble || hero.held || !throws_javelins(world, hero) || spare_stack(world)) return {};
    const Item* wanted = nullptr;
    for (const auto& tab : store.tabs)
        for (const auto& item : tab)
            if (is_type(world, item, "jave") && slot_for(world, item) != 0) wanted = &item;
    if (!wanted || room_in(world, panel::kInventory, *wanted).first >= 0) return {};
    const auto& layout = world.game_data->inv_layout[std::size_t(hero.character.header.cls % 7)];
    std::vector<const Item*> taken(std::size_t(layout.cols) * std::size_t(layout.rows), nullptr);
    for (const auto& item : hero.character.items) {
        if (item.location != place::kStored || item.panel != panel::kInventory) continue;
        const auto [width, height] = d2d::rules::item_size(world.game_data->rules, item.code);
        for (int row = item.row; row < std::min(item.row + height, layout.rows); ++row)
            for (int column = item.column; column < std::min(item.column + width, layout.cols); ++column)
                taken[std::size_t(row) * std::size_t(layout.cols) + std::size_t(column)] = &item;
    }
    const auto cell_at = [&](int column, int row) { return taken[std::size_t(row) * std::size_t(layout.cols) + std::size_t(column)]; };
    const int tall = d2d::rules::item_size(world.game_data->rules, wanted->code).second, open = int(std::ranges::count(taken, nullptr));
    int best_column = -1, best_top = 0, fewest = tall + 1;
    for (int column = 0; column < layout.cols; ++column)
        for (int top = 0; top + tall <= layout.rows; ++top) {
            int small = 0;
            bool movable = true;
            for (int row = top; row < top + tall; ++row) {
                const auto* item = cell_at(column, row);
                if (!item) continue;
                ++small;
                movable = movable && d2d::rules::item_size(world.game_data->rules, item->code) == std::pair{ 1, 1 };
            }
            if (!movable || small >= fewest || open - (tall - small) < small) continue;
            fewest = small;
            best_column = column;
            best_top = top;
        }
    if (best_column < 0) return {};
    const Item* moved = nullptr;
    for (int row = best_top; row < best_top + tall; ++row) if (cell_at(best_column, row)) moved = cell_at(best_column, row);
    for (int row = 0; row < layout.rows; ++row)
        for (int column = 0; column < layout.cols; ++column)
            if (moved && !cell_at(column, row) && !(column == best_column && row >= best_top && row < best_top + tall))
                return { d2d::game::cmd::ToCursor{ moved->id }, d2d::game::cmd::ToGrid{ panel::kInventory, column, row } };
    return {};
}

// Whether War Cry is what a Barbarian alone kills with, not what holds a pack for his party.
bool sings(const World& world, const World::Player& hero) {
    constexpr int kSinger = 10;
    return world.players.size() < 2 && points_in(world, hero, d2d::d2s::kBarbarian, "War Cry") >= kSinger;
}

bool casts_spells(const World& world) { return casts_spells(world, *world.actor); }

bool casts_spells(const World& world, const World::Player& hero) {
    const auto& character = hero.character;
    switch (character.character_class) {
    case d2d::d2s::kSorceress: case d2d::d2s::kNecromancer: return true;
    // Fissure comes at 12. Before it nine of a Druid's ten attacks are swings: alone, counted a caster, he took a
    // cracked wand, let it break, and at level 14 had 11 gold and no weapon.
    case d2d::d2s::kDruid: return character.stats.get(d2d::d2s::kLevel) >= 12;
    case d2d::d2s::kPaladin: {                                                            // once it has Blessed Hammer (builds.cpp)
        const auto& ids = world.game_data->skills.class_ids[std::size_t(d2d::d2s::kPaladin)];
        const auto hammer = world.game_data->skills.by_name.find("Blessed Hammer");
        const auto index = hammer == world.game_data->skills.by_name.end() ? ids.end() : std::ranges::find(ids, hammer->second);
        return index != ids.end() && character.stats.skills[std::size_t(index - ids.begin())] > 0;
    }
    case d2d::d2s::kAssassin: return character.stats.get(d2d::d2s::kLevel) >= 6;        // Fire Blast, then the sentries
    case d2d::d2s::kBarbarian: return sings(world, hero);
    default: return false;
    }
}

// Fight::mode_of_cast.
bool lays_traps(const World& world, const World::Player& hero) {
    return std::ranges::any_of(std::array{ "Wake of Fire Sentry", "Charged Bolt Sentry", "Lightning Sentry" },
                               [&](const char* name) { return has_point(world, hero, d2d::d2s::kAssassin, name); });
}

int stamina_needed(const World& world) {
    const auto& character = world.actor->character;
    if (character.stats.get(d2d::d2s::kLevel) >= 18) return 0;
    const int count = int(std::ranges::count_if(character.items, [](const Item& item) {
        return item.code == "vps" && (item.location == place::kBelt || (item.location == place::kStored && item.panel == panel::kInventory));
    }));
    return std::max(0, 3 - count);
}

int stamina_purchase(const World& world, const d2d::rules::Store& store) {
    if (store.npc < 0 || store.gamble || world.actor->held || !stamina_needed(world) || !free_cells(world)) return -1;
    const auto& stats = world.actor->character.stats;
    const auto gold = stats.get(d2d::d2s::kGold) + stats.get(d2d::d2s::kGoldBank);
    for (const auto& tab : store.tabs)
        for (const auto& item : tab)
            if (item.code == "vps" && gold >= 60 + d2d::rules::item_price(world.game_data->rules, item, store.npc_id, false, store.header, store.reduced))
                return item.id;
    return -1;
}

namespace {

// A boss whose element a potion takes 50 % of for 30 seconds (Misc.txt antidote, thawing).
struct Ward { std::string_view code, state; int quest, boss, level, waypoint, seller; };
constexpr std::array kWards{
    Ward{ "yps", "antidote", d2d::rules::AndyQuest::kQuest, d2d::rules::monster_ids::kAndariel, d2d::rules::level_ids::kCatacombsLevel4, d2d::rules::level_ids::kJailLevel1, d2d::rules::monster_ids::kAkara },
    Ward{ "wms", "thawing", d2d::rules::SevenTombsQuest::kQuest, d2d::rules::monster_ids::kDuriel, d2d::rules::level_ids::kDurielsLair, d2d::rules::level_ids::kArcaneSanctuary, d2d::rules::monster_ids::kLysander },
    // His cold waves strike several times over at arm's length.
    Ward{ "wms", "thawing", d2d::rules::EveQuest::kQuest, d2d::rules::EveQuest::kBaal, d2d::rules::EveQuest::kChamber, d2d::rules::level_ids::kWorldstoneKeepLevel2, d2d::rules::monster_ids::kMalah },
};

bool boss_dead(const World& world, const Ward& ward) {
    const auto& traveller = world.split_levels ? *world.actor : world.lead();
    const auto& header = traveller.character.header;
    const auto& bits = header.quests[std::size_t(std::clamp(header.active_difficulty(), 0, 2))];
    return d2d::rules::quest::bit(bits, ward.quest, 0) || d2d::rules::quest::bit(bits, ward.quest, 1);
}

bool carried(const Item& item) { return item.location == place::kBelt || (item.location == place::kStored && item.panel == panel::kInventory); }

int wards_carried(const World& world, std::string_view code) {
    return int(std::ranges::count_if(world.actor->character.items, [&](const Item& item) { return item.code == code && carried(item); }));
}

}  // namespace

// Two: the second for a fight gone back to. Neither runs out (Misc.txt PermStoreItem).
int ward_purchase(const World& world, const d2d::rules::Store& store) {
    constexpr int kWardsCarried = 2;
    if (store.npc < 0 || store.gamble || world.actor->held || free_cells(world) < 4) return -1;
    const auto& stats = world.actor->character.stats;
    const auto gold = stats.get(d2d::d2s::kGold) + stats.get(d2d::d2s::kGoldBank);
    for (const auto& ward : kWards) {
        if (!waypoint_lit(world, ward.waypoint) || boss_dead(world, ward)) continue;
        if (wards_carried(world, ward.code) >= kWardsCarried) continue;
        for (const auto& tab : store.tabs)
            for (const auto& item : tab)
                if (item.code == ward.code && gold >= 200 + d2d::rules::item_price(world.game_data->rules, item, store.npc_id, false, store.header, store.reduced)) return item.id;
    }
    return -1;
}

void drink_ward(const Snapshot& snap, Decision& decision) {
    if (!snap.world || snap.in_town) return;
    const auto& world = *snap.world;
    for (const auto& ward : kWards) {
        const bool dead = boss_dead(world, ward);
        if (!dead) {
            constexpr float kBossNear = 12.f;
            if (world.level->id != ward.level || std::ranges::none_of(world.fight.monsters, [&](const auto& monster) {
                    return monster.type == ward.boss && monster.alive() && std::hypot(monster.unit.x - snap.x, monster.unit.y - snap.y) < kBossNear;
                })) continue;
            if (std::ranges::any_of(world.actor->potion_states, [&](const auto& state) { return state.state == ward.state && world.now < state.until; })) continue;
        }
        // What's left over from him, unless another boss it's bought for is still to come.
        if (dead && std::ranges::any_of(kWards, [&](const Ward& other) { return other.code == ward.code && waypoint_lit(world, other.waypoint) && !boss_dead(world, other); })) continue;
        const auto& items = world.actor->character.items;
        const auto drink = std::ranges::find_if(items, [&](const Item& item) { return item.code == ward.code && carried(item); });
        if (drink == items.end()) continue;
        if (drink->location == place::kStored) decision.commands.emplace_back(d2d::game::cmd::UseItem{ drink->id });
        else if (drink->slot >= 0 && drink->slot < 4) decision.commands.emplace_back(d2d::game::cmd::UseBelt{ drink->slot, false });
        return;
    }
}

namespace {

bool potion_kind(std::string_view code, bool healing) { return !is_rejuv(code) && (healing ? is_healing(code) : is_mana(code)); }

int potions_carried(const World& world, bool healing) {
    return int(std::ranges::count_if(world.actor->character.items, [healing](const Item& item) {
        return potion_kind(item.code, healing) && (item.location == place::kBelt || (item.location == place::kStored && item.panel == panel::kInventory));
    }));
}

// A bought potion goes to the belt first (rules::store_buy), so a free box there is room too.
bool potion_room(const World& world) {
    const auto& items = world.actor->character.items;
    const int boxes = world.game_data->belts[std::size_t(d2d::game::belt_index(*world.game_data, items))].boxes;
    return free_cells(world) > 0 || std::ranges::count(items, int(place::kBelt), &Item::location) < boxes;
}

// Whether `wanted` holds for a hero of the party on their feet, asked with that hero acting.
bool any_hero(World& world, auto&& wanted) {
    auto& before = *world.actor;
    bool found = false;
    for (const auto& player : world.players) {
        if (found || !world.here(*player) || player->ghost || player->body || (player.get() != &world.lead() && !player->offline_follower)) continue;
        world.act_as(*player);
        found = wanted(*player);
    }
    world.act_as(before);
    return found;
}

}  // namespace

bool out_of_potions(const World& world) {
    return std::ranges::none_of(world.actor->character.items, [](const Item& item) { return is_healing(item.code) || is_rejuv(item.code); });
}

int mend_want(const World& world, const d2d::rules::Store& store, std::int64_t budget) {
    const auto* town = world.level ? world.game_data->town_of(world.level->id) : nullptr;
    if (!town || store.npc < 0 || std::size_t(store.npc) >= town->npcs.size() || store.gamble
        || !std::ranges::contains(kSmiths, town->npcs[std::size_t(store.npc)].hc_idx)) return -1;
    int worst = -1, worst_left = 75;
    for (const auto& item : world.actor->character.items) {
        // Javelins are counted, the spare stack's too, and wear out as well.
        const bool javelins = throws_javelins(world, *world.actor) && is_type(world, item, "jave");
        if (!d2d::rules::repair_all_takes(world.game_data->rules, item) && !(javelins && &item == spare_stack(world) && d2d::rules::needs_repair(world.game_data->rules, item))) continue;
        const int whole = javelins ? d2d::rules::stack_most(world.game_data->rules, item) : item.max_durability, have = javelins ? item.quantity : item.durability;
        if (whole <= 0) continue;
        const auto* info = info_of(world, item);
        const int share = std::min(have * 100 / whole, item.max_durability > 0 ? item.durability * 100 / item.max_durability : 100);
        const int left = share - (info && info->kind == 2 ? 100 : 0);
        if (left >= worst_left || share >= 75) continue;
        const int price = d2d::rules::repair_cost(world.game_data->rules, item, store.npc_id, store.header, store.reduced);
        if (price <= 0 || price > budget) continue;
        worst = item.id;
        worst_left = left;
    }
    return worst;
}

bool worn_down(const World& world) {
    return std::ranges::any_of(world.actor->character.items, [&](const Item& item) {
        return ((item.max_durability > 0 && item.durability * 2 <= item.max_durability) || stack_low(world, item, 2)) && d2d::rules::repair_all_takes(world.game_data->rules, item);
    });
}

bool weapon_failing(const World& world) {
    return std::ranges::any_of(world.actor->character.items, [&](const Item& item) {
        const auto* info = info_of(world, item);
        return item.location == place::kEquipped && item.slot == d2d::d2s::body_location::kRightArm && info && info->kind == 2
            && ((item.max_durability > 0 && !item.ethereal && item.durability * 5 <= item.max_durability)
                || (stack_low(world, item, 1) && item.quantity <= kJavelinsKept && (!spare_stack(world) || spare_stack(world)->quantity <= kJavelinsKept)));
    });
}

bool keepsake(const Item& item) { return item.quality == 5 || item.quality >= 7; }

int spear_to_sell(const World& world) {
    if (!throws_javelins(world, *world.actor)) return -1;
    const auto* held = worn_at(world, body::kRightArm);
    const auto* spare = spare_stack(world);
    const auto* info = held ? info_of(world, *held) : nullptr;
    return spare && info && info->kind == 2 && !keepsake(*held) && !world.by_hand.has(*held) && !is_type(world, *held, "jave") && !improves(world, *spare) && gear_score(world, *spare) > gear_score(world, *held) ? held->id : -1;
}

int bag_junk(const World& world, bool trip) {
    for (const auto& item : world.actor->character.items) {
        if (item.location != place::kStored || item.panel != panel::kInventory) continue;
        if (trip && (world.by_hand.has(item) || item.camp_locked || keepsake(item) || item.runeword || item.sockets
            || is_type(world, item, "rune") || is_type(world, item, "gem") || is_healing(item.code) || is_rejuv(item.code)
            || item.code == "tsc" || item.code == "tbk" || prize_base(world, item))) continue;
        if (fate_of(world, item) == ItemFate::sell) return item.id;
    }
    return -1;
}

bool short_of_potions(const World& world) {
    return potions_carried(world, true) * 2 < potions_needed(world, true)
        || (casts_spells(world) && potions_carried(world, false) * 2 < potions_needed(world, false));
}

bool party_lacks_ward(World& world, int npc) {
    constexpr int kWardGold = 300;                     // the potion's and what ward_purchase leaves
    return std::ranges::any_of(kWards, [&](const Ward& ward) {
        if (ward.seller != npc || !waypoint_lit(world, ward.waypoint) || boss_dead(world, ward)) return false;
        return any_hero(world, [&](const World::Player& player) {
            const auto& stats = player.character.stats;
            return wards_carried(world, ward.code) == 0 && free_cells(world) >= 4 && stats.get(d2d::d2s::kGold) + stats.get(d2d::d2s::kGoldBank) >= kWardGold;
        });
    });
}

bool party_lacks_javelins(World& world) {
    constexpr int kJavelinGold = 15000;                // three times a magic stack's price in Hell, as javelin_purchase asks
    return any_hero(world, [&](const World::Player& player) {
        const auto& stats = player.character.stats;
        return throws_javelins(world, player) && !spare_stack(world) && free_cells(world) >= 3 && stats.get(d2d::d2s::kGold) + stats.get(d2d::d2s::kGoldBank) >= kJavelinGold;
    });
}

bool party_short_of_potions(World& world) {
    return any_hero(world, [&](const World::Player&) { return short_of_potions(world); });
}

// d2d's own: only the leader's trips took the party to town, and a follower drank dry between them.
// One goes at a time, never with a body to raise, and not from a boss's own level. The Throne's
// between the waves: most of Act 5's deaths came there and in the Chamber, with no potions left.
// It sells what it picked up first: only the leader did, and the followers' bags filled while they were too
// poor to buy. 164 of 194 followers dead in Act 2 and on had no healing left, 121 of them no gold either.
bool supply_run(World& world) {
    namespace ids = d2d::rules::level_ids;
    constexpr std::uint32_t kAwayMs = 15000;
    static constexpr std::array kPotionSellers{ d2d::rules::monster_ids::kAkara, 202, d2d::rules::monster_ids::kOrmus, d2d::rules::monster_ids::kJamella, d2d::rules::monster_ids::kMalah };   // 202 Lysander
    auto& hero = *world.actor;
    if (!hero.offline_follower || hero.pmode >= 0 || no_way_home(world)) return false;
    if (std::ranges::contains(std::array{ ids::kDurielsLair, ids::kArreatSummit, ids::kWorldstoneChamber }, world.level->id)) return false;
    if (std::ranges::any_of(world.players, [](const auto& player) { return player->away_until != 0 || player->ghost || player->body; })) return false;
    const auto act = std::size_t(ids::act_of(world.level->id));
    if (act >= kPotionSellers.size() || !world.open_trade_away(kPotionSellers[act])) return false;
    const auto& store = hero.store;
    Item portal_scroll;                                  // Lysander stocks none: Drognan's costs the same
    portal_scroll.code = "tsc";
    const std::int64_t scroll = std::max<std::int64_t>(d2d::rules::item_price(world.game_data->rules, portal_scroll, store.npc_id, false, store.header, store.reduced), 0);
    auto& stats = hero.character.stats;
    const auto gold = stats.get(d2d::d2s::kGold) + stats.get(d2d::d2s::kGoldBank);
    std::int64_t junk_worth = 0;
    for (const auto& item : hero.character.items)
        if (item.location == place::kStored && item.panel == panel::kInventory && fate_of(world, item) == ItemFate::sell)
            junk_worth += d2d::rules::item_price(world.game_data->rules, item, store.npc_id, true, store.header, store.reduced);
    // Worth a trip: the scroll and a few potions after it.
    if (gold + junk_worth < scroll + 500 || (junk_worth <= 0 && potion_purchase(world, store) < 0 && !weapon_failing(world)) || !world.step_out(kAwayMs)) { hero.store = {}; return false; }
    for (int junk = bag_junk(world); junk >= 0; junk = bag_junk(world)) {
        const auto carried = hero.character.items.size();
        if (!world.deal(d2d::game::cmd::Sell{ junk }, world.now) || hero.character.items.size() == carried) break;
    }
    static_cast<void>(d2d::rules::pay(stats, scroll));            // the gold and the junk cover it
    // The smith's too, for half of what's left: in broken gear the potions only drag it out.
    std::int64_t budget = (stats.get(d2d::d2s::kGold) + stats.get(d2d::d2s::kGoldBank)) / 2;
    if (world.open_trade_away(kSmiths[act]))
        for (int worn = mend_want(world, hero.store, budget); worn >= 0; worn = mend_want(world, hero.store, budget)) {
            const auto before = stats.get(d2d::d2s::kGold) + stats.get(d2d::d2s::kGoldBank);
            if (!world.deal(d2d::game::cmd::Repair{ worn }, world.now)) break;
            const auto paid = before - stats.get(d2d::d2s::kGold) - stats.get(d2d::d2s::kGoldBank);
            if (paid <= 0) break;
            budget -= paid;
        }
    if (!world.open_trade_away(kPotionSellers[act])) return true;
    for (int bought = 0; bought < 40; ++bought) {
        const int potion = potion_purchase(world, store);
        if (potion < 0 || !world.deal(d2d::game::cmd::Buy{ potion, false }, world.now)) break;
    }
    hero.store = {};
    return true;
}

bool follower_buying(World& world, float reach) {
    const auto& leader = world.lead();
    return any_hero(world, [&](const World::Player& player) {
        return player.offline_follower && std::hypot(player.player.x - leader.player.x, player.player.y - leader.player.y) <= reach
            && (potion_purchase(world, leader.store) >= 0 || ward_purchase(world, leader.store) >= 0
                || !room_for_javelins(world, leader.store).empty() || spear_to_sell(world) >= 0
                || mend_want(world, leader.store, player.character.stats.get(d2d::d2s::kGold) + player.character.stats.get(d2d::d2s::kGoldBank)) >= 0
                || (!leader.store.gamble && party_gear_want(snapshot_from(world)) >= 0));
    });
}

// d2d's own: the offline party's heroes don't shop for themselves, so a
// follower buys from the leader's open shop with its own gold: healing first,
// then mana, up to potions_wanted, the dearest at a thirtieth of its purse.
int potion_purchase(const World& world, const d2d::rules::Store& store) {
    if (store.npc < 0 || store.gamble || world.actor->held || !potion_room(world)) return -1;
    const auto& character = world.actor->character;
    const auto gold = character.stats.get(d2d::d2s::kGold) + character.stats.get(d2d::d2s::kGoldBank);
    for (const bool healing : { true, false }) {
        const auto kind = [healing](std::string_view code) { return potion_kind(code, healing); };
        if (potions_carried(world, healing) >= potions_wanted(world, healing)) continue;
        int best = -1;
        std::int64_t best_price = -1;
        for (const auto& tab : store.tabs)
            for (const auto& item : tab) {
                if (!kind(item.code)) continue;
                const std::int64_t price = d2d::rules::item_price(world.game_data->rules, item, store.npc_id, false, store.header, store.reduced);
                if (price <= 0 || gold < 60 + price) continue;
                if (best >= 0 && (price <= best_price || price * 30 > gold)) continue;
                best = item.id;
                best_price = price;
            }
        if (best >= 0) return best;
    }
    return -1;
}

void drink_stamina(const Snapshot& snap, Decision& decision) {
    if (!snap.world || snap.in_town || !snap.running || !snap.walking) return;
    const auto& world = *snap.world;
    const auto& player = *world.actor;
    const auto& stats = player.character.stats;
    if (player.held || stats.get(d2d::d2s::kStamina) * 4 > stats.get(d2d::d2s::kMaxStamina)) return;
    if (world.now < player.stamina_pot.until || (world.now < player.boost.until && world.shrine_code(player.boost.shrine) == 14)) return;
    for (const auto& state : player.potion_states)
        if (state.state == "staminapot" && world.now < state.until) return;
    for (const auto& item : snap.items) {
        if (item.code != "vps") continue;
        if (item.location == place::kBelt && item.slot >= 0 && item.slot < 4)
            decision.commands.emplace_back(d2d::game::cmd::UseBelt{ item.slot, false });
        else if (item.location == place::kStored && item.panel == panel::kInventory)
            decision.commands.emplace_back(d2d::game::cmd::UseItem{ item.id });
        else continue;
        return;
    }
}

int potions_needed(const World& world, bool healing) {
    const auto& character = world.actor->character;
    const int boxes = world.game_data->belts[std::size_t(d2d::game::belt_index(*world.game_data, character.items))].boxes;
    if (healing) return boxes / 2 + 3;
    // An Amazon's strikes empty her 50 mana in seconds, and then she jabs: nine more potions, once there's gold for them.
    // Alone on 20 maps, 200 minutes each, she was in Act 3 sooner on 14 and later on 5.
    constexpr int kSpare = 300;                 // gold a level
    if (has_point(world, *world.actor, d2d::d2s::kAmazon, "Power Strike")
        && character.stats.get(d2d::d2s::kGold) + character.stats.get(d2d::d2s::kGoldBank) >= character.stats.get(d2d::d2s::kLevel) * kSpare) return boxes / 2 + 10;
    return boxes / 2 + (casts_spells(world) ? character.stats.get(d2d::d2s::kLevel) >= 24 ? 12 : character.stats.get(d2d::d2s::kLevel) >= 12 ? 8 : 4 : 1);
}

// Alone nobody holds the line while it drinks, and the way home costs more than the potions: 70 to 150 trips in five
// hours of Normal. It isn't short without them, though: a poor one stopped the story to earn their price.
int potions_wanted(const World& world, bool healing) {
    constexpr int kAlone = 5;
    return potions_needed(world, healing) + (world.players.size() < 2 && (healing || casts_spells(world)) ? kAlone : 0);
}

bool makes_kills(int character_class) {
    using namespace d2d::d2s;
    return character_class == kPaladin || character_class == kSorceress || character_class == kDruid || character_class == kAssassin;
}

float advisory_property(const World& world, const World::Player& hero, const d2d::d2s::ItemProp& prop) {
    return prop_score(world, hero, prop, casts_spells(world, hero));
}

namespace {

// What a weapon's own lines do to its blows, for one who lives by them.
struct Blows {
    int low = 0, high = 0, both = 0;                // flat damage: stats 21, 22 and 111
    int speed = 0, deadly = 0;                      // attack speed and deadly strike, percent
    int aim = 0;                                    // attack rating
    int element = 0;                                // the most its fire, lightning, cold and magic add to a blow
};

// Takes the line into `blows`; false for one that isn't about them.
bool joins_blows(Blows& blows, const d2d::d2s::ItemProp& prop, int level) {
    int which = prop.stat, value = int(prop.value);
    const auto rows = d2d::rules::per_level_rows();
    if (const auto row = std::ranges::find(rows, which, &d2d::rules::PerLevelRow::source); row != rows.end()) {
        which = row->target;
        value = value * level >> row->shift;
    }
    switch (which) {
    case stat::kMinDamage: blows.low += value; return true;
    case stat::kMaxDamage: blows.high += value; return true;
    case stat::kNormalDamage: blows.both += value; return true;
    case stat::kFasterAttackRate: blows.speed += value; return true;
    case stat::kDeadlyStrike: blows.deadly += value; return true;
    case stat::kToHit: blows.aim += value; return true;
    case stat::kFireMaxDamage: case stat::kLightningMaxDamage: case stat::kColdMaxDamage: case stat::kMagicMaxDamage: blows.element += value; return true;
    default: return false;
    }
}

// How many times over a weapon's own damage lands: his strength, and a Barbarian's Frenzy and mastery of it, with the
// blows that doubles (Skills.txt). Hell's monsters resist blows and elements about alike (MonStats.txt).
// Its lightning lands once: a Barbarian of 73 put a Bone Wand of 1-432 in the place of a flail with Honor (2026-12-28).
float blow_factor(const World& world, const World::Player& hero, const Item& weapon) {
    constexpr int kFirst = 28, kMore = 5, kCritical = 35;           // the masteries' Param3, 4 and 6
    constexpr int kFrenzyFirst = 90, kFrenzyMore = 5, kDoubleSwing = 8;
    const auto points = [&](const char* name) { return points_in(world, hero, d2d::d2s::kBarbarian, name); };
    const char* mastery = is_type(world, weapon, "blun") ? "Mace Mastery" : is_type(world, weapon, "axe") ? "Axe Mastery" : is_type(world, weapon, "swor") ? "Sword Mastery" : "";
    int percent = int(hero.character.stats.get(d2d::d2s::kStr));
    int critical = 0;
    if (const int learned = points(mastery); learned > 0) {
        percent += kFirst + (learned - 1) * kMore;
        critical = kCritical * 110 * learned / (100 * (learned + 6));
    }
    if (const int learned = points("Frenzy"); learned > 0) percent += kFrenzyFirst + (learned - 1) * kFrenzyMore + points("Double Swing") * kDoubleSwing;
    return (1.f + float(percent) / 100.f) * (1.f + float(critical) / 100.f);
}

// How many more of his blows land with this much attack rating on a weapon, one for none: his own is five a point of
// dexterity and what he wears, and with that half land. Honor's 200 took a Barbarian of 73 in Hell from half to two thirds.
float aim_factor(const World& world, const World::Player& hero, int aim) {
    int own = 5 * int(hero.character.stats.get(d2d::d2s::kDex));
    for (const auto& item : hero.character.items) {
        const auto* info = info_of(world, item);
        if (item.location != place::kEquipped || !info || info->kind == 2 || !d2d::game::gear_active(item)) continue;
        for (const auto& prop : item.props) own += prop.stat == stat::kToHit ? int(prop.value) : 0;
    }
    const float more = 1.f + float(std::max(aim, 0)) / float(std::max(own, 50));
    return 2.f * more / (1.f + more);
}

// How fast he swings with this much attack speed on a weapon and the rest of what he wears, a hundred for a plain one
// (rules::attack_speed: diminished, less the weapon's own, the skill's as it is, -85 to 75 in all).
int swing_rate(const World& world, const World::Player& hero, int speed, int weapon_speed) {
    int worn = 0;
    for (const auto& item : hero.character.items) {
        const auto* info = info_of(world, item);
        if (item.location != place::kEquipped || !info || info->kind == 2 || !d2d::game::gear_active(item)) continue;
        for (const auto& prop : item.props) worn += prop.stat == stat::kFasterAttackRate ? int(prop.value) : 0;
    }
    int skill = 0;                                  // Frenzy's at its most: Skills.txt row 147, Param5 and 6, 0 to 50
    if (const int points = points_in(world, hero, d2d::d2s::kBarbarian, "Frenzy"); points > 0)
        skill = 50 * 110 * points / (100 * (points + 6)) - d2d::rules::kSequenceRatePenalty;
    return d2d::rules::attack_speed(100, worn + speed, weapon_speed, skill);
}

// How much of a stat an item gives, what's in its sockets too.
int given_by(const World& world, const Item& item, int which) {
    int sum = 0;
    const auto add = [&](const std::vector<d2d::d2s::ItemProp>& props) {
        for (const auto& prop : props) sum += prop.stat == which ? int(prop.value) : 0;
    };
    add(item.props);
    for (const auto& filler : item.socketed_items) add(d2d::rules::socket_props(world.game_data->rules, item, filler));
    return sum;
}

// What the hero's other gear gives of it, once `item` is on: of two rings, or a weapon in each hand, the lesser goes.
int others_give(const World& world, const World::Player& hero, const Item& item, int which) {
    const auto& types = world.game_data->rules.types;
    const auto* info = info_of(world, item);
    const auto type = types.find(info->type);
    const bool both = is_type(world, item, "ring") || (info->kind == 2 && fills_both(world, hero));
    int sum = 0, least = 0, replaced = 0;
    for (const auto& worn : hero.character.items) {
        if (worn.location != place::kEquipped || &worn == &item || !d2d::game::gear_active(worn)) continue;
        const int gives = given_by(world, worn, which);
        sum += gives;
        const auto* held = info_of(world, worn);
        if (type == types.end() || !held || held->kind != info->kind || !std::ranges::contains(type->second.body, worn.slot)) continue;
        least = replaced++ == 0 ? gives : std::min(least, gives);
    }
    const bool replaces = item.location != place::kEquipped && replaced >= (both ? 2 : 1);
    return replaces ? sum - least : sum;
}

// The speed of the weapon in her right hand, 0 with none.
int held_speed(const World& world, const World::Player& hero) {
    for (const auto& item : hero.character.items) {
        const auto* info = info_of(world, item);
        if (item.location != place::kEquipped || item.slot != d2d::d2s::body_location::kRightArm || !info || info->kind != 2) continue;
        const auto base = world.game_data->rules.item_base.find(item.code);
        return base == world.game_data->rules.item_base.end() ? 0 : base->second.speed;
    }
    return 0;
}

// Alex's: faster cast and hit recovery count by the step. An animation takes whole ticks, so a Sorceress casts no faster
// at 80 than at 63, and next at 105. The rates are FUN_00623f50's, on the class's own AnimData.
float step_worth(const World& world, const World::Player& hero, const Item& item, int which, bool caster) {
    constexpr int kMost = 200;                      // beyond it no class has a step it could reach
    constexpr float kNearer = 0.3f;                 // of the next step's worth, for coming nearer: else no first piece of two is ever worn
    const int given = given_by(world, item, which);
    if (given == 0) return 0.f;
    const bool casts = which == stat::kFasterCastRate, traps = lays_traps(world, hero), lays = which == stat::kFasterAttackRate;
    if (lays && !traps) return 0.f;
    const int weapon = lays ? held_speed(world, hero) : 0;
    const auto anim = world.game_data->anim_data.find(std::string(d2d::game::kCharCode[std::size_t(hero.character.character_class)]) + (casts ? "SC1HS" : lays ? "S21HS" : "GH1HS"));
    if (anim == world.game_data->anim_data.end() || anim->second.speed == 0 || anim->second.frames == 0) return 0.f;
    const int length = int(anim->second.frames) * 256;
    const auto ticks = [&](int value) {
        const int rate = casts ? d2d::rules::cast_speed(int(anim->second.speed), value)
            : lays ? d2d::rules::attack_speed(int(anim->second.speed), value, weapon, 0) : d2d::rules::get_hit_rate(int(anim->second.speed), value);
        return (length + std::max(rate, 1) - 1) / std::max(rate, 1);
    };
    const auto worth = [&](int value) {
        const int at_least = std::clamp(value, 0, kMost), now = ticks(at_least);
        int from = at_least, next = at_least;
        while (from > 0 && ticks(from - 1) == now) --from;
        while (next < kMost && ticks(next) == now) ++next;
        const float here = float(ticks(0)) / float(now), after = float(ticks(0)) / float(ticks(next));
        return here + (next > from ? kNearer * (after - here) * float(at_least - from) / float(next - from) : 0.f);
    };
    // What doing it twice as fast is worth. She lays five and lets them work, where a Sorceress casts all the while.
    const float whole = casts ? (caster && !traps ? 190.f : 15.f) : lays ? 95.f : 45.f;
    const int others = others_give(world, hero, item, which);
    return whole * (worth(others + given) - worth(others));
}

}  // namespace

float gear_score(const World& world, const Item& item) { return gear_score(world, *world.actor, item); }

float gear_score(const World& world, const World::Player& hero, const Item& item) {
    const auto* info = info_of(world, item);
    if (!info) return 0.f;
    const bool caster = casts_spells(world, hero), striker = has_point(world, hero, d2d::d2s::kAmazon, "Power Strike"), thrower = info->kind == 2 && throws_javelins(world, hero);
    const auto level = hero.character.stats.get(d2d::d2s::kLevel);
    float score = 0.5f;
    int enhanced = 0, most = 0, defense = 0;        // the last two what a level adds to its damage and defense
    // A fighter's weapon: its speed and deadly strike multiply its damage, so they're worth more on a hard one. By the
    // point, 60% attack speed was 12 damage on a club and on Grief. An Amazon's mana, not her speed, holds her Jab.
    const bool fights = info->kind == 2 && !caster && hero.character.character_class != d2d::d2s::kAmazon;
    Blows blows;
    const auto add = [&](const std::vector<d2d::d2s::ItemProp>& props) {
        for (const auto& prop : props) {
            if (prop.stat == stat::kFasterCastRate || prop.stat == stat::kFasterGetHitRate) continue;          // step_worth
            if (fights && joins_blows(blows, prop, int(level))) continue;
            score += prop_score(world, hero, prop, caster);
            if (prop.stat == stat::kMaxDamagePercent) enhanced += prop.value;
            if (prop.stat == stat::kMaxDamagePercentPerLevel) enhanced += int(prop.value * level >> 3);
            if (prop.stat == stat::kMaxDamagePerLevel) most += int(prop.value * level >> 3);
            if (prop.stat == stat::kArmorPerLevel) defense += int(prop.value * level >> 3);
            // Alex's: attack speed first. Plain javelins are quicker than a spear, but on an Amazon's 50 mana she jabs half
            // the time: 78 damage a second with a Trident, 45 with them, and Act 3 in one solo game of six, not four.
            if (striker && prop.stat == stat::kFasterAttackRate) score += float(prop.value) * 0.9f;
            if (thrower && prop.stat == d2d::rules::kReplenishQuantity) score += 30.f;
            if (thrower && prop.stat == d2d::rules::kExtraStack) score += float(prop.value) * 0.3f;
        }
    };
    add(item.props);
    for (const auto& filler : item.socketed_items) add(d2d::rules::socket_props(world.game_data->rules, item, filler));
    for (const int which : { stat::kFasterCastRate, stat::kFasterGetHitRate, stat::kFasterAttackRate }) score += step_worth(world, hero, item, which, caster);
    const auto& bases = world.game_data->rules.item_base;
    const auto base = bases.find(item.code);
    if (info->kind == 1) {
        score += float(std::max(item.defense, 0) + defense) * 0.12f;
        if (base != bases.end()) score += float(base->second.block) * 0.4f;
        if (info->belt >= 0 && info->belt < int(world.game_data->belts.size()))
            score += float(world.game_data->belts[std::size_t(info->belt)].boxes) * 1.5f;           // a belt's rows are potions at hand
    } else if (info->kind == 2 && base != bases.end()) {
        const float damage = float(base->second.mindam + base->second.maxdam) / 2.f * (1.f + float(enhanced) / 100.f) * (item.ethereal ? 1.5f : 1.f) + float(most) / 2.f;
        if (fights) {
            constexpr float kDeadlyShare = 0.75f;   // the rest are blows his mastery doubled already
            const float whole = damage + float(blows.low + blows.high) / 2.f + float(blows.both);
            const float hard = 1.f + float(std::clamp(blows.deadly, 0, 100)) / 100.f * kDeadlyShare;
            const float element = float(blows.element) * std::min(0.4f, 1.5f / blow_factor(world, hero, item));
            score += (whole * 3.f * hard + element) * aim_factor(world, hero, blows.aim) * float(swing_rate(world, hero, blows.speed, base->second.speed)) / float(swing_rate(world, hero, 0, 0));
        } else score += damage * (caster ? 0.1f : thrower ? 0.5f : 3.f) * (1.f - float(std::clamp(base->second.speed, -40, 40)) / 150.f);
    }
    // His mastery is of these, 28% and 8 more a point.
    if (info->kind == 2 && swings_both(world, hero) && !is_type(world, item, "blun")) score *= 0.75f;
    if (thrower && is_type(world, item, "jave")) {
        // Lightning does her damage, whatever the point it's on, but only javelins throw it. A stack thrown down to
        // the last few gives way to the spare.
        if (base != bases.end()) score -= float(base->second.speed) * 0.5f;
        score += 200.f + float(d2d::rules::stack_most(world.game_data->rules, item)) * 0.3f;
        if (item.quantity <= kJavelinsKept) score *= 0.2f;
    }
    // Jab and the strikes want a spear or javelins: another blade is only till she has one.
    if (info->kind == 2 && hero.character.character_class == d2d::d2s::kAmazon && !is_type(world, item, "jave") && !is_type(world, item, "spea")) score *= 0.1f;
    if (item.max_durability > 0 && item.durability <= 0) score *= 0.2f;
    return score;
}

namespace {

constexpr int kTrialId = 1 << 30;

// Whether all he wore and still wears can be worn on: boots of fifteen strength may hold up his mail, and taken off for
// better ones they left it on him for nothing.
bool keeps_the_rest(const World& world, const std::vector<Item>& before, std::vector<Item> after) {
    const auto& character = world.actor->character;
    const auto& data = *world.game_data;
    const int cls = character.header.cls;
    d2d::game::refresh_set_lists(data, after);
    d2d::rules::settle_requirements(data.rules, after, [&] { return d2d::game::wearer(data, cls, after, character.stats); },
                                    [&](const Item& piece) { return d2d::game::required_level(data, piece, cls); });
    return std::ranges::all_of(after, [&](const Item& piece) {
        if (piece.location != place::kEquipped || d2d::game::gear_active(piece)) return true;
        const auto was = std::ranges::find(before, piece.id, &Item::id);
        return was == before.end() || !d2d::game::gear_active(*was);
    });
}

// Preview the same inventory operations for vendor stock, drops and bag items.
// EquipFromBag only supports head, neck, torso, gloves and boots.
bool goes_on(const World& world, std::vector<Item> items, int id, std::vector<d2d::game::Command>* commands = nullptr) {
    namespace cmd = d2d::game::cmd;
    const auto& character = world.actor->character;
    const auto& data = *world.game_data;
    const auto item = std::ranges::find(items, id, &Item::id);
    if (item == items.end()) return false;
    const int cls = character.header.cls;
    const auto wearer = d2d::game::wearer(data, cls, items, character.stats);
    const int needed = d2d::game::required_level(data, *item, cls);
    std::optional<Item> hand;
    const auto& layout = data.inv_layout[std::size_t(cls)];
    if (d2d::rules::bag_equip_slot(data.rules, items, hand, id, wearer, needed) >= 0) {
        if (!d2d::rules::equip_from_bag(data.rules, items, hand, id, wearer, needed, layout.cols, layout.rows, nullptr)) return false;
        if (!keeps_the_rest(world, character.items, items)) return false;
        if (commands) commands->emplace_back(cmd::EquipFromBag{ id });
        return true;
    }
    int slot = slot_for(world, *item);
    if (slot == body::kRightRing || slot == body::kLeftRing) {
        const auto* right = worn_at(world, body::kRightRing);
        const auto* left = worn_at(world, body::kLeftRing);
        slot = right && (!left || gear_score(world, *left) < gear_score(world, *right)) ? body::kLeftRing : body::kRightRing;
    } else if (slot == body::kRightArm || slot == body::kLeftArm) {
        const auto* info = info_of(world, *item);
        if (!info) return false;
        slot = info->kind == 2 ? body::kRightArm : body::kLeftArm;
        if (const auto* right = worn_at(world, body::kRightArm); info->kind == 2 && right && fills_both(world, *world.actor)) {
            const auto* left = worn_at(world, body::kLeftArm);
            const auto* held = left ? info_of(world, *left) : nullptr;
            const auto* wielded = info_of(world, *right);
            if (!(wielded && wielded->two_handed) && (!held || held->kind != 2 || gear_score(world, *left) < gear_score(world, *right))) slot = body::kLeftArm;
        }
    } else if (slot != body::kBelt) return false;
    if (!d2d::rules::pick_up(items, hand, std::size_t(item - items.begin()))) return false;
    if (!d2d::rules::equip(data.rules, items, hand, slot, wearer, needed, layout.cols, layout.rows)) return false;
    if (slot == body::kBelt) {
        const auto boxes = [&](const auto& worn) { return data.belts[std::size_t(d2d::game::belt_index(data, worn))].boxes; };
        if (boxes(items) < boxes(character.items)) return false;
    }
    std::pair<int, int> spot{};
    if (hand) {
        std::vector<const Item*> placed;
        for (const auto& other : items)
            if (other.location == place::kStored && other.panel == panel::kInventory) placed.push_back(&other);
        const auto [width, height] = d2d::rules::item_size(data.rules, hand->code);
        spot = d2d::rules::free_spot(data.rules, placed, layout.cols, layout.rows, width, height, true);
        if (spot.first < 0) return false;
    }
    if (!keeps_the_rest(world, character.items, items)) return false;
    if (commands) {
        commands->emplace_back(cmd::ToCursor{ id });
        commands->emplace_back(cmd::ToBody{ slot });
        if (hand) commands->emplace_back(cmd::ToGrid{ panel::kInventory, spot.first, spot.second });
    }
    return true;
}

}  // namespace

bool equip_spare(const World& world, std::vector<d2d::game::Command>& commands) {
    const auto& items = world.actor->character.items;
    for (const auto& item : items) {
        if (item.location != place::kStored || item.panel != panel::kInventory || item.camp_locked
            || (item.max_durability > 0 && item.durability * 5 <= item.max_durability)) continue;
        const auto* info = info_of(world, item);
        if (info && info->kind == 2 && goes_on(world, items, item.id, &commands)) return true;
    }
    return false;
}

bool equip_upgrade(const World& world, std::vector<d2d::game::Command>& commands, bool trip_weapon) {
    int best = -1;
    float best_gain = 1.f;
    const auto& items = world.actor->character.items;
    for (const auto& item : items) {
        if (item.location != place::kStored || item.panel != panel::kInventory) continue;
        if (trip_weapon) {
            const auto* info = info_of(world, item);
            if (!info || info->kind != 2 || info->two_handed || item.ethereal || item.camp_locked || world.by_hand.has(item)
                || (item.max_durability > 0 && item.durability * 5 <= item.max_durability)) continue;
        }
        const float gain = gain_of(world, item);
        if (gain <= best_gain || waits_for_honor(world, item) || !goes_on(world, items, item.id)) continue;
        best_gain = gain;
        best = item.id;
    }
    return best >= 0 && goes_on(world, items, best, &commands);
}

static std::pair<int, int> spot_among(const World& world, const std::vector<Item>& items, const Item& item) {
    const auto& layout = world.game_data->inv_layout[std::size_t(world.actor->character.header.cls % 7)];
    std::vector<const Item*> placed;
    for (const auto& other : items)
        if (other.location == place::kStored && other.panel == panel::kInventory) placed.push_back(&other);
    return d2d::rules::bag_spot(world.game_data->rules, placed, layout.cols, layout.rows, item);
}

bool improves(const World& world, const Item& item) {
    if (gain_of(world, item) <= 1.f) return false;
    const auto& items = world.actor->character.items;
    if (std::ranges::contains(items, item.id, &Item::id)) return goes_on(world, items, item.id);
    const auto in_way = potions_in_way(world, item);
    if (!in_way) return false;
    auto trial = items;                                          // a shop's or the floor's: as if in the bags already
    std::erase_if(trial, [&](const Item& held) { return std::ranges::contains(*in_way, held.id); });
    const auto [column, row] = spot_among(world, trial, item);
    if (column < 0) return false;
    auto& added = trial.emplace_back(item);
    added.id = kTrialId;
    added.location = place::kStored;
    added.panel = panel::kInventory;
    added.column = column;
    added.row = row;
    return goes_on(world, std::move(trial), kTrialId);
}

float wear_gain(const World& world, const Item& item) { return improves(world, item) ? gain_of(world, item) : 0.f; }

std::pair<int, int> room_in(const World& world, int grid, const Item& item) {
    const auto& character = world.actor->character;
    const auto& data = *world.game_data;
    const auto& layout = grid == panel::kCube ? data.cube_layout : grid == panel::kStash ? data.stash_layout[character.expansion ? 1 : 0]
                                                                                        : data.inv_layout[std::size_t(character.header.cls % 7)];
    std::vector<const Item*> placed;
    for (const auto& other : character.items)
        if (other.location == place::kStored && other.panel == grid) placed.push_back(&other);
    if (grid == panel::kInventory) return d2d::rules::bag_spot(data.rules, placed, layout.cols, layout.rows, item);
    const auto [width, height] = d2d::rules::item_size(data.rules, item.code);
    return d2d::rules::free_spot(data.rules, placed, layout.cols, layout.rows, width, height, true);
}

// Room for `width` by `height`: the potions there, fewest first; nullopt when more than potions is in the way.
static std::optional<std::vector<int>> potions_over(const World& world, int width, int height) {
    const auto& tables = world.game_data->rules;
    const auto& layout = world.game_data->inv_layout[std::size_t(world.actor->character.header.cls % 7)];
    std::optional<std::vector<int>> fewest;
    for (int row = 0; row + height <= layout.rows; ++row)
        for (int column = 0; column + width <= layout.cols; ++column) {
            std::vector<int> found;
            const bool clears = std::ranges::all_of(world.actor->character.items, [&](const Item& held) {
                if (held.location != place::kStored || held.panel != panel::kInventory) return true;
                const auto [wide, high] = d2d::rules::item_size(tables, held.code);
                if (held.column >= column + width || held.column + wide <= column || held.row >= row + height || held.row + high <= row) return true;
                found.push_back(held.id);
                return held.code.starts_with("hp") || held.code.starts_with("mp");
            });
            if (clears && (!fewest || found.size() < fewest->size())) fewest = std::move(found);
        }
    return fewest;
}

// d2d's own: of 160 saved heroes 43 had room for a shield or a suit of armor, the rest's bags were full of potions, and
// no shop's gear was ever weighed: level 10 to 18 things worn in Hell beside 100,000 gold.
// What it takes the place of goes into the bags: two Paladins, Heraldic and Aerin Shields four cells tall on their arms,
// saw 25 shops each and never had room to change to a Large Shield, three tall.
std::optional<std::vector<int>> potions_in_way(const World& world, const Item& item) {
    const auto& tables = world.game_data->rules;
    const auto [width, height] = d2d::rules::item_size(tables, item.code);
    const int slot = slot_for(world, item);
    const auto* info = info_of(world, item);
    const auto* worn = slot == 0 ? nullptr : worn_at(world, slot == body::kRightArm && info && info->kind == 1 ? int(body::kLeftArm) : slot);
    if (worn) {
        const auto [wide, high] = d2d::rules::item_size(tables, worn->code);
        if (auto both = potions_over(world, std::max(width, wide), std::max(height, high))) return both;
    }
    return potions_over(world, width, height);
}

bool buy_with_room(const World& world, const d2d::rules::Store& store, int good, std::vector<d2d::game::Command>& commands) {
    std::vector<int> in_way;
    for (const auto& tab : store.tabs)
        if (const auto item = std::ranges::find(tab, good, &Item::id); item != tab.end()) in_way = potions_in_way(world, *item).value_or(std::vector<int>{});
    for (const int potion : in_way) commands.emplace_back(d2d::game::cmd::Sell{ potion });
    commands.emplace_back(d2d::game::cmd::Buy{ good, false });
    return !in_way.empty();
}

int free_cells(const World& world) {
    const auto& character = world.actor->character;
    const auto& layout = world.game_data->inv_layout[std::size_t(character.header.cls % 7)];
    int cells = layout.cols * layout.rows;
    for (const auto& item : character.items)
        if (item.location == place::kStored && item.panel == panel::kInventory) {
            const auto [width, height] = d2d::rules::item_size(world.game_data->rules, item.code);
            cells -= width * height;
        }
    return cells;
}

namespace {

constexpr int kLootForGoldLevel = 30;           // below it magic is still picked up to wear
constexpr int kAlonePurse = 1200;               // gold a level: with less a hero alone picks up what sells

// Hell's potions and its fallen mercenary cost a party more than it earned.
bool short_of_gold(const World& world) {
    constexpr std::int64_t kShort = 20000, kShortForHell = 150000;
    constexpr int kHellNearLevel = 60;
    const auto& stats = world.actor->character.stats;
    return stats.get(d2d::d2s::kGold) + stats.get(d2d::d2s::kGoldBank) < (stats.get(d2d::d2s::kLevel) < kHellNearLevel ? kShort : kShortForHell);
}

// What a vendor gives for it: any will do, they differ by little.
int sale_price(const World& world, const Item& item) {
    return d2d::rules::item_price(world.game_data->rules, item, "akara", true, world.actor->character.header, 0);
}

}  // namespace

bool leads_party(const World& world) {
    return world.lead().autopiloted && std::ranges::any_of(world.players, [](const auto& hero) { return hero->offline_follower; });
}

// Magic things nobody can read, no gold for a scroll, and they're in the way: an Amazon's bags were full of them, so
// nothing sold, no weapon went in, and she fought with her fists for two hours.
bool unread_for_good(const World& world) {
    constexpr int kCrowded = 12;                    // free cells
    return penniless(world) && (free_cells(world) < kCrowded || (unarmed(world) && !casts_spells(world)))
        && std::ranges::none_of(world.actor->character.items, [](const Item& item) { return item.code == "isc" || (item.code == "ibk" && item.quantity > 0); });
}

// A graded spare may be an upgrade for another hero in the next ten levels.
static bool worn_later(const World& world, const Item& item) {
    std::array<int, 2> slots{ body::kRightRing, body::kLeftRing };
    if (item.code != "rin") {
        const auto* info = info_of(world, item);
        if (!info) return false;
        const auto& types = world.game_data->rules.types;
        const auto type = types.find(info->type);
        if (type == types.end()) return false;
        slots = type->second.body;
    }
    return std::ranges::any_of(world.players, [&](const auto& hero) {
        if (!hero->autopiloted && !hero->offline_follower) return false;
        const auto& character = hero->character;
        const int required = d2d::game::required_level(*world.game_data, item, character.header.cls);
        return future_upgrade(required - int(character.stats.get(d2d::d2s::kLevel)), slots, item, character.items,
                              [&](const Item& piece) { return gear_score(world, *hero, piece); });
    });
}

// Gear a person picked up or stashed is theirs: worn if it's better, else put by, never sold.
static ItemFate persons_fate(const World& world, const Item& item) {
    if (item.identified && improves(world, item)) return ItemFate::wear;
    if (throws_javelins(world, *world.actor) && &item == spare_stack(world)) return ItemFate::keep;
    if (!item.identified && item.quality >= 4 && !(item.quality == 4 && unread_for_good(world))) return ItemFate::identify;
    if (item.location == place::kStored && item.panel == panel::kStash) return ItemFate::stash;
    if (is_type(world, item, "char") || world.actor != &world.lead()) return ItemFate::keep;           // a charm works from the bags
    return shares_out(world) || room_in(world, panel::kStash, item).first >= 0 ? ItemFate::stash : ItemFate::keep;
}

ItemFate fate_of(const World& world, const Item& item) {
    const int level = int(world.actor->character.stats.get(d2d::d2s::kLevel));
    if (item.location == place::kEquipped) return ItemFate::wear;
    if (item.location == place::kBelt) return ItemFate::belt;
    if (is_quest_item(world, item) || item.code == "box") return ItemFate::keep;
    if (world.by_hand.has(item)) return persons_fate(world, item);
    if (loot_filter().reserves(item.code)) {
        if (item.panel == panel::kStash) return ItemFate::stash;
        return world.actor == &world.lead() && (shares_out(world) || room_in(world, panel::kStash, item).first >= 0)
            ? ItemFate::stash : ItemFate::keep;
    }
    // With the hero's stash full the shared one took these, and nobody counts nor fetches the runes in there: a Barbarian
    // killed the Countess 36 times for an Amn and a Sol, and each went to the shared stash as he came home.
    if (world.actor == &world.lead() && item.location == place::kStored && item.panel == panel::kInventory && shares_out(world)
        && is_type(world, item, "rune") && rune_kept(world, item.code) && room_in(world, panel::kStash, item).first < 0) return ItemFate::keep;
    if (item.code == "key" || is_type(world, item, "bowq") || is_type(world, item, "xboq")) return ItemFate::sell;
    if (base_wanted(world, item) || for_mercenary(world, item) || polearm_part(world, item) || sol_gem(world, item)) return ItemFate::keep;
    // Insight, for his own hands once there's room for what's in them.
    if (world.actor == &world.lead() && meditates(item)) return ItemFate::keep;
    if (!item.identified && item.quality == 4 && unread_for_good(world)) return ItemFate::sell;
    // Without room in the stash it stays in the bags while they have plenty; a follower's waits for town (share_gear).
    if (prize_base(world, item)) {
        constexpr int kPlenty = 16;                 // free cells
        if (item.location == place::kStored && item.panel == panel::kStash) return ItemFate::stash;
        if (world.actor == &world.lead() && (shares_out(world) || room_in(world, panel::kStash, item).first >= 0)) return ItemFate::stash;
        if (free_cells(world) >= kPlenty) return ItemFate::keep;
    }
    ItemView view;
    view.code = item.code;
    view.quality = item.quality;
    view.identified = item.identified;
    view.location = item.location;
    view.sockets = item.sockets;
    view.socketed = item.socketed;
    view.ilvl = item.ilvl;
    if (item.identified && improves(world, item)) return ItemFate::wear;
    if (item.panel == panel::kStash && magic_find_ring(item)) return ItemFate::stash;
    if (const auto fate = spare_ring_fate(item)) {
        if (*fate == ItemFate::sell && !worn_later(world, item)) return *fate;
        // Without room in the stash it stays in the bags; a follower's goes by the leader (share_gear).
        return world.actor != &world.lead() || shares_out(world) || room_in(world, panel::kStash, item).first >= 0 ? ItemFate::stash : ItemFate::keep;
    }
    // Apply the same upgrade exception to graded armor and amulets, including stash cleanup.
    if (item.code != "rin" && item.location == place::kStored) {
        if (const auto grade = grade_of(world.game_data->rules, item)) {
            const bool wanted = grade->valuable() || worn_later(world, item);
            if (item.panel == panel::kStash && wanted) return ItemFate::stash;
            if (item.panel == panel::kInventory) {
                if (!wanted) return ItemFate::sell;
                if (world.actor != &world.lead() || shares_out(world) || room_in(world, panel::kStash, item).first >= 0) return ItemFate::stash;
                if (item.code == "amu") return ItemFate::keep;
                // Four cells and more: with the stash full it goes the way of any other rare.
            }
        }
    }
    if (throws_javelins(world, *world.actor) && &item == spare_stack(world)) return ItemFate::keep;
    if (is_type(world, item, "char")) {                                        // it works from the bags, while there's room
        if (!item.identified) return ItemFate::identify;
        const float score = gear_score(world, item);
        if (item.panel == panel::kInventory && charm_carried(world, item)) return ItemFate::keep;
        if (!charm_half(world) && score >= 6.f && free_cells(world) >= 16) return ItemFate::keep;
        if (protected_charm(item, loot_filter())) {
            if (item.panel == panel::kStash) return ItemFate::stash;
            if (world.actor != &world.lead() || (!shares_out(world) && room_in(world, panel::kStash, item).first < 0)) return ItemFate::keep;
            return ItemFate::stash;
        }
        return score >= 12.f || keepsake(item) ? ItemFate::stash : ItemFate::sell;
    }
    const auto fate = item_fate(view, level);
    const auto* info = info_of(world, item);
    const bool no_place = fate == ItemFate::stash && world.actor == &world.lead() && item.location == place::kStored && item.panel == panel::kInventory
        && !shares_out(world) && room_in(world, panel::kStash, item).first < 0;
    if (fate == ItemFate::stash && info && info->kind != 0 && item.quality <= 3) {
        // A socketed base: worth its place only if a few runes could finish it.
        // Alone with the stash full it's sold: a Sorceress with 146,000 gold carried two staves, a scepter and a hammer
        // about, had room for one mana potion, and went home every minute for the next.
        if (no_place && world.players.size() < 2) return ItemFate::sell;
        if (item.runeword) return world.actor->offline_follower ? ItemFate::sell : ItemFate::stash;      // a follower has no stash
        // In a party those it can use are wanted (base_wanted) and each hero finds its own: the rest filled the stash.
        return item.sockets <= 4 && suits_class(world, item) && !leads_party(world) ? ItemFate::stash : ItemFate::sell;
    }
    if (fate == ItemFate::keep && item.identified && item.quality >= 4 && info && (info->kind != 0 || is_type(world, item, "ring") || is_type(world, item, "amul")))
        return ItemFate::sell;                                                // magic, and no better than what's worn
    // Heroes too poor for potions carried perfect gems worth 30000 through Nightmare, and rares no use to them. What
    // the stash holds stays there, and uniques, sets and the runes from Hel up are kept.
    if (fate == ItemFate::stash && level >= kLootForGoldLevel) {
        if (item.identified && item.quality == 6 && info && info->kind != 0 && gain_of(world, item) <= 1.f) return ItemFate::sell;
        if (short_of_gold(world) && (is_type(world, item, "gem") || (is_type(world, item, "rune") && item.code < "r15" && !rune_kept(world, item.code)))) return ItemFate::sell;
    }
    if (fate == ItemFate::stash && item.identified && item.quality == 4 && !is_type(world, item, "rune")) return ItemFate::sell;
    // No room for it in there: 13 runes stayed in an Assassin's bags, so nothing came out of her stash to be sold either,
    // Khalim's Flail had no place, and she began the game again and beat the Council thirty times over.
    // Alone and short of gold the middling ones go too, for up to 25,000 each.
    const bool needy = world.players.size() < 2 && level >= kLootForGoldLevel && world.actor->character.stats.get(d2d::d2s::kGold) + world.actor->character.stats.get(d2d::d2s::kGoldBank) < std::int64_t(level) * kAlonePurse;
    const bool dear = keepsake(item) || (is_type(world, item, "rune") && (item.code >= (needy ? "r21" : "r15") || rune_kept(world, item.code)));
    if (no_place && !dear) return ItemFate::sell;
    return fate;
}

int dear_loot(const World& world, const Item& item) {
    constexpr int kAloneFrom = 24, kDear = 40;                 // gold a level
    const auto* info = info_of(world, item);
    const auto& stats = world.actor->character.stats;
    const int level = int(stats.get(d2d::d2s::kLevel));
    if (!info || info->kind == 0 || world.players.size() > 1 || level < kAloneFrom
        || stats.get(d2d::d2s::kGold) + stats.get(d2d::d2s::kGoldBank) >= std::int64_t(level) * kAlonePurse) return 0;
    const int price = sale_price(world, item);
    return price >= level * kDear ? price : 0;
}

bool worth_picking(const World& world, const Item& item) {
    const auto& character = world.actor->character;
    // A quest's chest and boss drop one for each in the game, and a hero may hold one: the leader of eight tried each of
    // the other seven for five seconds, and stood 40 to 65 seconds by each of Khalim's chests (2026-12-31).
    if (world.loot.character == &character && !world.loot.may_take(item)) return false;
    const int level = int(character.stats.get(d2d::d2s::kLevel));
    // The leader operates quest objects and the Cube for the party.
    if (is_quest_item(world, item) || item.code == "box") {
        if (world.actor == &world.lead()) return true;
        // A reward each: Radament's book.
        return item.code == "ass" && d2d::rules::quest::bit(world.actor->character.header.quests[std::size_t(std::clamp(character.header.active_difficulty(), 0, 2))], 9, 5)
            && !std::ranges::contains(character.items, item.code, &Item::code) && room_in(world, panel::kInventory, item).first >= 0;
    }
    const auto carried = [&](auto&& wanted) {
        return int(std::ranges::count_if(character.items, [&](const Item& had) { return wanted(had) && (had.location == place::kBelt || had.location == place::kStored); }));
    };
    // A Necromancer with full bags went for one potion a thousand times, in the leader's way, till a new game.
    const auto fits = [&] {
        const int boxes = world.game_data->belts[std::size_t(d2d::game::belt_index(*world.game_data, character.items))].boxes;
        return d2d::rules::belt_box(world.game_data->rules, character.items, item, boxes) >= 0 || room_in(world, panel::kInventory, item).first >= 0;
    };
    if (item.code == "vps") return stamina_needed(world) > 0 && room_in(world, panel::kInventory, item).first >= 0;
    if (is_rejuv(item.code)) return carried([](const Item& had) { return is_rejuv(had.code); }) < 8 && fits();
    if (is_healing(item.code)) return carried([](const Item& had) { return is_healing(had.code); }) < potions_wanted(world, true) && fits();
    if (is_mana(item.code)) return carried([](const Item& had) { return is_mana(had.code); }) < potions_wanted(world, false) && fits();
    if (item.code == "tsc" || item.code == "isc") {
        const std::string_view tome = item.code == "tsc" ? "tbk" : "ibk";
        const auto book = std::ranges::find(character.items, tome, &Item::code);
        return book != character.items.end() ? book->quantity < 15 : carried([&](const Item& had) { return had.code == item.code; }) < 2 && fits();
    }
    const auto* info = info_of(world, item);
    if (!info) return false;
    // Four heroes in Nightmare's fourth and fifth acts left things worth up to 30,000 gold each lying for want of room,
    // 25 cells of potions in their bags, and went back to Normal to earn the price of more.
    const int dear = dear_loot(world, item);
    if (room_in(world, panel::kInventory, item).first < 0) {
        std::vector<d2d::game::Command> step;
        return dear > 0 && make_way(world, item, step, dear);
    }
    if (dear > 0) return true;
    // Short of gold, whatever sells well, for whichever class: they walked past what sold for 13000.
    // Alone sooner and for less: a Paladin spent 52000 gold on 361 potions in Nightmare's first act, sold ten things, and
    // was still earning gold in the moor an hour later. Picking up more he was in the second act by then.
    constexpr int kAloneFrom = 24, kAloneRoom = 9;
    if (world.players.size() < 2 && info->kind != 0 && level >= kAloneFrom && free_cells(world) >= kAloneRoom
        && character.stats.get(d2d::d2s::kGold) + character.stats.get(d2d::d2s::kGoldBank) < std::int64_t(level) * kAlonePurse
        && sale_price(world, item) >= level * (penniless(world) ? 6 : 12)) return true;
    if (level >= kLootForGoldLevel && short_of_gold(world) && free_cells(world) >= 12 && sale_price(world, item) >= level * 20) return true;
    if (level < kLootForGoldLevel && info->kind != 0 && penniless(world) && sale_price(world, item) >= std::max(level * 8, 40)) return true;
    if (is_type(world, item, "rune") || is_type(world, item, "char") || is_type(world, item, "jewl")) return true;
    if (keepsake(item)) return true;
    if (is_type(world, item, "ring") || is_type(world, item, "amul")) return item.quality >= 4;
    if (polearm_part(world, item) || sol_gem(world, item)) return true;
    if (is_type(world, item, "gem")) return item.code.starts_with("gp") || item.code == "skz";
    if (base_wanted(world, item) || for_mercenary(world, item) || prize_base(world, item)) return true;
    if (info->kind == 0 || !suits_class(world, item)) return false;
    if (throws_javelins(world, *world.actor) && is_type(world, item, "jave") && !spare_stack(world) && slot_for(world, item) != 0) return true;
    if (item.quality == 6) return true;
    // Magic: to wear while leveling, or for the gold while that's short.
    const auto wealth = character.stats.get(d2d::d2s::kGold) + character.stats.get(d2d::d2s::kGoldBank);
    if (item.quality == 4) return level < 30 || (wealth < 20000 && free_cells(world) >= 12);
    return improves(world, item);
}

RunewordPlan runeword_plan(const World& world) {
    RunewordPlan best;
    const auto& character = world.actor->character;
    const auto& tables = world.game_data->rules;
    if (!character.expansion) return best;
    float best_gain = 5.f;
    for (const auto& base : character.items) {
        if (base.location != place::kStored || base.runeword || !base.socketed || base.sockets < 2 || !base.socketed_items.empty() || !base.identified || world.by_hand.has(base)) continue;
        if (!suits_class(world, base)) continue;
        for (const auto& row : tables.runewords) {
            if (!row.complete || (row.ladder && !tables.ladder_runewords) || int(row.runes.size()) != base.sockets) continue;
            RunewordPlan plan{ base.id, {} };
            Item made = base;
            for (const auto& code : row.runes) {
                const auto rune = std::ranges::find_if(character.items, [&](const Item& item) {
                    return item.code == code && item.location == place::kStored && !std::ranges::contains(plan.runes, item.id); });
                if (rune == character.items.end() || rune_kept(world, code)) break;                // make_word's
                plan.runes.push_back(rune->id);
                made.socketed_items.push_back(*rune);
            }
            if (plan.runes.size() != row.runes.size() || !d2d::rules::make_runeword(tables, made, tables.ladder_runewords)) continue;
            if (const float gain = gain_of(world, made); gain > best_gain) { best_gain = gain; best = std::move(plan); }
        }
    }
    return best;
}

}  // namespace d2d::autopilot
