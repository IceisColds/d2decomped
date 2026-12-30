// SPDX-License-Identifier: GPL-3.0-or-later
// Where each class's stat and skill points go, what it attacks with and
// what it keeps up. Names are Skills.txt's `skill` column: "Fire Trauma" is
// Fire Blast, "Quickness" Burst of Speed, "Shock Field" Shock Web,
// "Eruption" Fissure.
#include "autopilot.hpp"
#include "fighter.hpp"
#include "gear.hpp"

#include <d2s.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <monster_ids.hpp>
#include <quests.hpp>
#include <rules.hpp>
#include <skills.hpp>
#include <uniques.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace d2d::autopilot {

namespace {

const std::vector<SkillPlan>& leveling_plan(int character_class) {
    static const std::vector<SkillPlan> kAmazon{
        // Power Strike does 45 of lightning at 5 points and 145 at 12, her javelin 9, and adds 10% a point to Charged
        // Strike. Alone at level 17 she still had 5, and three hours in was in Act 2.
        { "Jab", 1 }, { "Power Strike", 12 }, { "Charged Strike", 20 }, { "Critical Strike", 3 }, { "Inner Sight", 1 },
        { "Dodge", 2 }, { "Avoid", 2 }, { "Valkyrie", 1 },
    };
    static const std::vector<SkillPlan> kSorceress{
        // Fire Bolt till Fire Ball may be learned: a point in it costs no more mana, and adds to Fire Ball. She had 3 at
        // level 12, and five in Static Field, which was next in the plan. That waits for level 24's: with less than
        // five it reaches no further than a boss's arms.
        // Ice Blast for the Grand Vizier of Chaos, whom fire can't hurt: he heals 1.2% of his life a second, and Static
        // Field, a tenth of what he has left past his resistance, held him at a fifth for forty minutes.
        { "Fire Bolt", 4 }, { "Warmth", 2 }, { "Ice Blast", 3, 22 }, { "Fire Ball", 20 }, { "Fire Bolt", 12 }, { "Frozen Armor", 1 }, { "Static Field", 1 },
        { "Teleport", 1 }, { "Static Field", 5 },
    };
    static const std::vector<SkillPlan> kNecromancer{
        // A solo summoner's guide of Alex's. A point in Skeleton Mastery gives each skeleton 2 damage and 8 life (Skills.txt),
        // where one at Raise Skeleton 8 strikes for 2 and has 74. Skeletons first: alone he was in the Den of Evil for
        // 15 minutes with the curse first, half of that with two of them.
        { "Raise Skeleton", 2 }, { "Skeleton Mastery", 1 }, { "Raise Skeleton", 3 }, { "Amplify Damage", 1 }, { "Clay Golem", 1 }, { "Corpse Explosion", 1 }, { "Raise Skeleton", 8 }, { "Golem Mastery", 1 },
        { "Raise Skeleton", 10 }, { "Skeleton Mastery", 5 }, { "Corpse Explosion", 3 }, { "Raise Skeleton", 12 }, { "Skeleton Mastery", 6 }, { "Decrepify", 1 }, { "Skeleton Mastery", 8 }, { "Raise Skeleton", 20 }, { "Skeleton Mastery", 20 },
    };
    static const std::vector<SkillPlan> kPaladin{
        { "Might", 1 }, { "Zeal", 4 }, { "Holy Fire", 20 },
    };
    static const std::vector<SkillPlan> kBarbarian{
        // Alex's: a weapon in each hand, Double Swing from 6 and Frenzy from 24.
        { "Bash", 1 }, { "Mace Mastery", 4 }, { "Double Swing", 6 }, { "Double Throw", 1 }, { "Shout", 1 }, { "Frenzy", 1 }, { "Battle Orders", 1 }, { "Mace Mastery", 10 },
        { "Frenzy", 12 }, { "Battle Orders", 5 },
        // Five points give 40 to all resistances. In 24 games of 100 minutes from before Nightmare's Mephisto, with six of
        // his points moved there from Frenzy, 20 were in Act 4, not 15, and he left the game 1.8 times each, not 3.2.
        { "Natural Resistance", 5, 0, true }, { "Frenzy", 20 }, { "Mace Mastery", 20 },
        // Alone he goes on so: a point in Double Swing adds 8% to Frenzy, and Berserk hurts what no blow does, in Hell.
        { "Battle Command", 1 }, { "Berserk", 1 }, { "Battle Orders", 20 }, { "Double Swing", 20 }, { "Increased Speed", 1 },
    };
    static const std::vector<SkillPlan> kDruid{
        // Fissure from 12, by his own hand between two: a Tornado of a few points does less until he may learn 20.
        { "Firestorm", 5 }, { "Molten Boulder", 4 }, { "Oak Sage", 1 }, { "Cyclone Armor", 1 }, { "Eruption", 20 }, { "Oak Sage", 4 }, { "Firestorm", 10 },
    };
    static const std::vector<SkillPlan> kAssassin{
        // Wake of Fire as soon as she may, and Fire Blast, which adds 8% to it a point. Two points for lightning, which
        // she needs at 24 anyway: Witch Doctor Endugu is immune to fire, and she went at him by hand among his dolls.
        // Alex's: Burst of Speed, as traps go down at the attack's speed. With one point in 13 ticks, not 15.
        { "Fire Trauma", 1 }, { "Quickness", 1, 10 }, { "Charged Bolt Sentry", 1, 17 }, { "Wake of Fire Sentry", 20 }, { "Fire Trauma", 20 },
    };
    switch (character_class) {
    case d2d::d2s::kAmazon: return kAmazon;
    case d2d::d2s::kSorceress: return kSorceress;
    case d2d::d2s::kNecromancer: return kNecromancer;
    case d2d::d2s::kPaladin: return kPaladin;
    case d2d::d2s::kBarbarian: return kBarbarian;
    case d2d::d2s::kDruid: return kDruid;
    default: return kAssassin;
    }
}

const std::vector<SkillPlan>& endgame_plan(int character_class) {
    // Alex's: Lightning Fury for packs, Charged Strike for the rest. In Hell she hit one blow in five; Penetrate and
    // dexterity (next_stat) make it one in two. Critical Strike doubles a blow's physical damage, next to none of hers.
    static const std::vector<SkillPlan> kAmazon{
        // Alone she has no one to stand before her: what a Valkyrie needs from 24 on, and her at 30.
        { "Charged Strike", 10 }, { "Dopplezon", 1, 0, true }, { "Evade", 1, 0, true }, { "Valkyrie", 1, 0, true }, { "Lightning Fury", 20 }, { "Penetrate", 3 }, { "Charged Strike", 20 }, { "Penetrate", 6 },
        { "Lightning Strike", 20 }, { "Valkyrie", 5 }, { "Power Strike", 20 }, { "Lightning Bolt", 20 },
    };
    static const std::vector<SkillPlan> kSorceress{
        { "Frozen Orb", 9 }, { "Static Field", 6 }, { "Frozen Orb", 20 }, { "Frozen Armor", 1 }, { "Warmth", 3 }, { "Teleport", 1 }, { "Fire Ball", 20 },
        { "Cold Mastery", 5 }, { "Fire Mastery", 12 }, { "Fire Bolt", 20 }, { "Meteor", 20 }, { "Cold Mastery", 17 },
    };
    static const std::vector<SkillPlan> kNecromancer{
        // Alex's: skeletons take the blows and make the first corpses for Corpse Explosion. Without a few points in Bone
        // Spear he waits for others to make them. Decrepify for Diablo, whom he may meet at 24 alone.
        { "Amplify Damage", 1 }, { "Raise Skeleton", 12 }, { "Skeleton Mastery", 6 }, { "Decrepify", 1 }, { "Skeleton Mastery", 8 }, { "Corpse Explosion", 10 }, { "Bone Armor", 1 }, { "Clay Golem", 1 }, { "Raise Skeleton", 20 },
        { "Corpse Explosion", 20 }, { "Decrepify", 3 }, { "Bone Spear", 20 }, { "Skeleton Mastery", 20 }, { "Decrepify", 8 }, { "Summon Resist", 1 }, { "Bone Spirit", 20 },
    };
    static const std::vector<SkillPlan> kPaladin{
        // Resist Fire for the Chaos Sanctuary, Resist Lightning for the council and Mephisto (aura_for): at one point
        // they reach three cells, short of half the party. Redemption is for a Paladin alone (Fighter::redeems).
        { "Blessed Hammer", 6 }, { "Resist Fire", 3 }, { "Blessed Hammer", 20 }, { "Concentration", 5 }, { "Redemption", 3, 0, true }, { "Holy Shield", 1 }, { "Resist Lightning", 3 }, { "Vigor", 20 }, { "Concentration", 20 }, { "Blessed Aim", 20 },
        { "Holy Shield", 20 }, { "Meditation", 1 },
    };
    static const std::vector<SkillPlan> kBarbarian{
        // Alex's: for the party first. Battle Orders is everyone's life, 35% and 3 more a point, and a point in it adds
        // twice to Concentrate what one there does. War Cry holds a pack (Fighter::cry).
        { "Concentrate", 1 }, { "Battle Orders", 20 }, { "Battle Command", 1 }, { "Find Item", 1 }, { "War Cry", 12 }, { "Berserk", 1 }, { "Battle Cry", 8 }, { "Find Item", 5 },
        { "Natural Resistance", 5 }, { "Concentrate", 20 }, { "War Cry", 20 }, { "Shout", 10 },
    };
    static const std::vector<SkillPlan> kDruid{
        // The wind: a bear in front at one point, his Oak Sage for everyone's life.
        { "Tornado", 20 }, { "Summon Grizzly", 1 }, { "Hurricane", 20 }, { "Oak Sage", 10 }, { "Cyclone Armor", 10 }, { "Twister", 20 }, { "Oak Sage", 20 }, { "Cyclone Armor", 20 },
    };
    static const std::vector<SkillPlan> kAssassin{
        // Lightning Sentry with Death Sentry, each 12% more to the other a point. Till they have points enough
        // the Charged Bolt Sentries, which add as much to Lightning Sentry, do the work.
        // Fire Blast before Shock Field: each trap skill adds 9% a point to it, and every third point in it gives a
        // Death Sentry a shot more (Fighter::choose, for what's immune to lightning).
        { "Quickness", 1 }, { "Lightning Sentry", 20 }, { "Fade", 1 }, { "Death Sentry", 20 }, { "Charged Bolt Sentry", 20 }, { "Fire Trauma", 20 },
        { "Shock Field", 20 }, { "Shadow Master", 1 },
    };
    switch (character_class) {
    case d2d::d2s::kAmazon: return kAmazon;
    case d2d::d2s::kSorceress: return kSorceress;
    case d2d::d2s::kNecromancer: return kNecromancer;
    case d2d::d2s::kPaladin: return kPaladin;
    case d2d::d2s::kBarbarian: return kBarbarian;
    case d2d::d2s::kDruid: return kDruid;
    default: return kAssassin;
    }
}

// A Necromancer alone turns to bone for Nightmare: a Bone Spear goes through a pack and needs no corpse first. With
// skeletons four of them were at the High Council or Mephisto for up to eight hours, often without one to raise; on the
// same saves with this three were past Mephisto within the hour. From the death of Normal's Baal on, wherever he is:
// one went back to Normal for gold and Akara made him a summoner again there with his last reset, so he sat at
// Nightmare's High Council for 150 minutes.
bool sings_alone(const Snapshot& snap) {
    constexpr int kSingFrom = 60;
    if (snap.character_class != d2d::d2s::kBarbarian || !snap.world || snap.world->players.size() > 1) return false;
    // From Nightmare's Baal on, there too: he's back for gold, and Akara there still owes him a reset. Hell's wants its Den
    // of Evil cleared, which one alone passes by.
    const auto& header = snap.world->actor->character.header;
    return (snap.level >= kSingFrom && (snap.difficulty >= 2 || d2d::rules::quest::bit(header.quests[1], d2d::rules::EveQuest::kQuest, 0))) || sings(*snap.world, *snap.world->actor);
}

const std::vector<SkillPlan>& endgame_plan(const Snapshot& snap) {
    static const std::vector<SkillPlan> kBone{
        { "Amplify Damage", 1 }, { "Bone Armor", 1 }, { "Clay Golem", 1 }, { "Bone Spear", 20 }, { "Decrepify", 1 }, { "Bone Spirit", 20 }, { "Teeth", 20 }, { "Bone Prison", 20 },
        { "Bone Wall", 20 },
    };
    // Alex's: alone in Hell he sings. War Cry's damage is its own, not a weapon's, and a point in each of the other
    // cries adds 6%.
    static const std::vector<SkillPlan> kSinger{
        { "Battle Orders", 1 }, { "War Cry", 20 }, { "Natural Resistance", 5 }, { "Battle Cry", 20 }, { "Taunt", 20 }, { "Howl", 20 }, { "Battle Orders", 20 },
    };
    const bool alone = snap.world && snap.world->players.size() < 2;
    if (sings_alone(snap)) return kSinger;
    if (snap.character_class != d2d::d2s::kNecromancer || !alone) return endgame_plan(snap.character_class);
    const auto& normal = snap.world->lead().character.header.quests[0];
    const bool past_normal = snap.difficulty > 0 || d2d::rules::quest::bit(normal, d2d::rules::EveQuest::kQuest, 0);
    return past_normal ? kBone : endgame_plan(snap.character_class);
}

int saved_points(const Snapshot& snap, int index) {
    return index < 0 || index >= 30 ? 0 : int(snap.skills[std::size_t(index)]);
}

// `index` itself, or the skill before it in the tree that's still missing,
// -1 when none of them can take the point yet.
int learnable(const Snapshot& snap, int index, int depth = 0) {
    const auto& tables = snap.game_data->rules;
    const auto& rows = tables.class_skills[std::size_t(snap.character_class)];
    if (index < 0 || std::size_t(index) >= rows.size() || depth > 6) return -1;
    const std::array<int, 4> attributes{ int(snap.strength), int(snap.energy), int(snap.dexterity), int(snap.vitality) };
    if (d2d::rules::can_learn(tables, snap.character_class, index, snap.skills, snap.level, attributes)) return index;
    for (const int required : rows[std::size_t(index)].req)
        if (required >= 0 && saved_points(snap, required) == 0)
            if (const int first = learnable(snap, required, depth + 1); first >= 0) return first;
    return -1;
}

}  // namespace

std::vector<SkillPlan> skill_plan(int character_class, bool endgame) {
    return endgame ? endgame_plan(character_class) : leveling_plan(character_class);
}

// A Druid's bear and Hurricane come at 30; with the points he has before that, Fissure fights better.
int endgame_level(int character_class) {
    constexpr int kWindLevel = 30;
    return character_class == d2d::d2s::kDruid ? kWindLevel : kEndgameLevel;
}

// A Barbarian's endgame is shouts, for a party. Alone he goes on with Frenzy. A Sorceress and an Assassin alone wait
// till 30: at 24 one point in Frozen Orb, or lightning traps too dear to lay, took the place of 20 in fire.
int endgame_level(const Snapshot& snap) {
    constexpr int kNever = 100, kFireTill = 30;
    if (!snap.world || snap.world->players.size() > 1) return endgame_level(snap.character_class);
    if (snap.character_class == d2d::d2s::kBarbarian) return sings_alone(snap) ? 1 : kNever;
    if (snap.character_class == d2d::d2s::kSorceress || snap.character_class == d2d::d2s::kAssassin) return kFireTill;
    return endgame_level(snap.character_class);
}

int skill_id_named(const Snapshot& snap, std::string_view name) {
    if (!snap.game_data) return -1;
    const auto found = snap.game_data->skills.by_name.find(std::string(name));
    return found == snap.game_data->skills.by_name.end() ? -1 : found->second;
}

int class_skill_index(const Snapshot& snap, std::string_view name) {
    const int skill_id = skill_id_named(snap, name);
    if (skill_id < 0) return -1;
    const auto& ids = snap.game_data->skills.class_ids[std::size_t(std::clamp(snap.character_class, 0, 6))];
    const auto found = std::ranges::find(ids, skill_id);
    return found == ids.end() ? -1 : int(found - ids.begin());
}

int next_skill_index(const Snapshot& snap, bool endgame) {
    if (snap.skill_points <= 0 || !snap.game_data) return -1;
    for (const auto& step : endgame ? endgame_plan(snap) : leveling_plan(snap.character_class)) {
        const int index = class_skill_index(snap, step.name);
        if (index < 0 || snap.level < step.from || saved_points(snap, index) >= step.want) continue;
        if (step.alone && snap.world && snap.world->players.size() > 1) continue;
        if (const int learn = learnable(snap, index); learn >= 0) return learn;
    }
    return -1;
}

int misspent_points(const Snapshot& snap) {
    if (!snap.game_data) return 0;
    int spent = 0;
    for (const auto points : snap.skills) spent += points;
    for (std::size_t index = 0; index < snap.skills.size(); ++index) {
        if (snap.skills[index] == 0) continue;
        int want = 1;                                        // a prerequisite
        for (const auto& step : endgame_plan(snap))
            if (class_skill_index(snap, step.name) == int(index)) want = std::max(want, step.want);
        spent -= std::min(int(snap.skills[index]), want);
    }
    return spent;
}

// d2d's own: a reset is worth it for what a build is made of, too. A hero who leveled by another plan has its points
// where this one wants them only later, so misspent_points finds nothing: a Barbarian had 5 in Battle Orders at level
// 40, not 17. In 63 pairs of games of 40 to 47 minutes from Nightmare and Normal's Act 4 his reset took the party's
// deaths from 233 to 117.
bool behind_plan(const Snapshot& snap) {
    struct Mainstay { int character_class; std::string_view name; };
    constexpr Mainstay kMainstays[] = { { d2d::d2s::kAmazon, "Lightning Fury" }, { d2d::d2s::kBarbarian, "Battle Orders" }, { d2d::d2s::kBarbarian, "War Cry" },
                                        { d2d::d2s::kNecromancer, "Raise Skeleton" }, { d2d::d2s::kAssassin, "Death Sentry" } };
    if (std::ranges::none_of(kMainstays, [&](const Mainstay& mainstay) { return mainstay.character_class == snap.character_class; })) return false;
    Snapshot fresh;
    fresh.game_data = snap.game_data;
    fresh.character_class = snap.character_class;
    fresh.level = snap.level;
    fresh.difficulty = snap.difficulty;
    fresh.world = snap.world;
    fresh.strength = snap.strength;
    fresh.energy = snap.energy;
    fresh.dexterity = snap.dexterity;
    fresh.vitality = snap.vitality;
    fresh.skill_points = snap.skill_points;
    for (const auto points : snap.skills) fresh.skill_points += points;
    for (int next = next_skill_index(fresh, true); next >= 0; next = next_skill_index(fresh, true)) {
        ++fresh.skills[std::size_t(next)];
        --fresh.skill_points;
    }
    return std::ranges::any_of(kMainstays, [&](const Mainstay& mainstay) {
        const int index = mainstay.character_class == snap.character_class ? class_skill_index(snap, mainstay.name) : -1;
        return index >= 0 && saved_points(fresh, index) >= saved_points(snap, index) + kMisspent; });
}

bool gains_by_reset(const Snapshot& snap) {
    return snap.level >= endgame_level(snap) && (misspent_points(snap) >= kMisspent || behind_plan(snap));
}

int next_stat(const Snapshot& snap) {
    if (snap.stat_points <= 0) return -1;
    // Strength and dexterity enough for the gear of the level, some energy
    // for a caster's first levels, then life.
    // An Assassin's traps are spells: with a fighter's points she went home for mana 20 times in 110 minutes, and with
    // these earned a fifth more experience on each of four maps.
    const bool caster = snap.character_class == d2d::d2s::kSorceress || snap.character_class == d2d::d2s::kNecromancer || snap.character_class == d2d::d2s::kAssassin;
    // A caster wears light things. With a fighter's strength a Necromancer of level 9 had 57 life, an Amazon of 8 had 128,
    // and a Druid of 5 65. He has little use for Energy before Fissure: he swings.
    const bool light = caster || snap.character_class == d2d::d2s::kDruid;
    const int want_strength = light ? std::min(12 + snap.level * 5 / 4, 75) : std::min(25 + snap.level * 5 / 4, 110);
    // Fara has a plain flail from level 14 on: two do 71 damage a second at 18, the two scepters he held for want of
    // seven points 45.
    constexpr int kFlailLevel = 12, kFlailDexterity = 35;
    const bool flails = snap.character_class == d2d::d2s::kBarbarian && snap.level >= kFlailLevel;
    const int want_dexterity = snap.character_class == d2d::d2s::kAmazon && snap.level >= kEndgameLevel ? std::min(20 + snap.level * 3 / 2, 130)
                                                                                                          : std::max(std::min(20 + snap.level / 2, 50), flails ? kFlailDexterity : 0);
    // Keep Fire Bolt available through the early packs before investing in armor requirements.
    if (snap.character_class == d2d::d2s::kSorceress && snap.level < kEndgameLevel && snap.energy < 60) return 1;
    if (snap.strength < want_strength) return 0;
    if (!light && snap.dexterity < want_dexterity) return 2;
    if (caster && snap.energy < std::min(35 + snap.level, 100)) return 1;
    // Over 150 minutes in Hell's first act, four maps, a singer with two Spirits had 53 million experience on 10 Energy and
    // 60 on 110, and got past Andariel twice; with Frenzy and his own flails 35 (2026-12-29).
    constexpr int kSingersEnergy = 110;
    if (sings_alone(snap) && snap.energy < kSingersEnergy) return 1;
    // Blessed Hammers on a Paladin's mana: a handful, then swings that don't hurt anything.
    if (snap.character_class == d2d::d2s::kPaladin && snap.level >= kEndgameLevel && snap.energy < std::min(snap.level, 60)) return 1;
    return 3;
}

const std::vector<Attack>& attacks_of(int character_class) {
    // Resist: 0 physical, 1 magic, 2 fire, 3 lightning, 4 cold, 5 poison.
    static const std::vector<Attack> kAmazon{
        { "Charged Strike", AttackStyle::melee, 1.f, 3 }, { "Lightning Strike", AttackStyle::melee, 1.f, 3 }, { "Power Strike", AttackStyle::melee, 1.f, 3 },
        { "Jab", AttackStyle::melee, 1.f, 0 },
    };
    static const std::vector<Attack> kSorceress{
        { "Frozen Orb", AttackStyle::missile, 7.f, 4 }, { "Fire Ball", AttackStyle::missile, 8.f, 2 }, { "Fire Bolt", AttackStyle::missile, 8.f, 2 },
        { "Ice Blast", AttackStyle::missile, 8.f, 4 }, { "Charged Bolt", AttackStyle::missile, 5.f, 3 }, { "Ice Bolt", AttackStyle::missile, 8.f, 4 },
    };
    // The spear first: it goes through a whole pack, and at 20 points does over three times what a new Bone Spirit does.
    static const std::vector<Attack> kNecromancer{
        { "Bone Spear", AttackStyle::missile, 8.f, 1 }, { "Bone Spirit", AttackStyle::missile, 8.f, 1 }, { "Teeth", AttackStyle::missile, 7.f, 1 },
    };
    static const std::vector<Attack> kPaladin{
        { "Blessed Hammer", AttackStyle::around, 1.6f, 1 }, { "Zeal", AttackStyle::melee, 1.f, 0 },
    };
    static const std::vector<Attack> kBarbarian{
        // A singer's alone (sings): round him, whatever he holds.
        { "War Cry", AttackStyle::around, 1.5f, 0 },
        // The first two only with a weapon in each hand (Fight::skill_status).
        { "Frenzy", AttackStyle::melee, 1.f, 0 }, { "Double Swing", AttackStyle::melee, 1.f, 0 },
        { "Concentrate", AttackStyle::melee, 1.f, 0 }, { "Berserk", AttackStyle::melee, 1.f, 1 }, { "Bash", AttackStyle::melee, 1.f, 0 },
    };
    static const std::vector<Attack> kDruid{
        // Fissure lies two seconds; he throws the wind meanwhile. A Tornado goes astray: none hit five cells off.
        { "Eruption", AttackStyle::spot, 6.f, 2 }, { "Tornado", AttackStyle::missile, 3.f, 0 }, { "Twister", AttackStyle::missile, 3.f, 0 },
        { "Molten Boulder", AttackStyle::missile, 6.f, 2 }, { "Firestorm", AttackStyle::missile, 3.5f, 2 },
    };
    static const std::vector<Attack> kAssassin{
        // Of the traps after the first, whichever does most to the monster (Fighter::attack_for).
        { "Death Sentry", AttackStyle::trap, 8.f, 3 }, { "Lightning Sentry", AttackStyle::trap, 8.f, 3 }, { "Wake of Fire Sentry", AttackStyle::trap, 8.f, 2 },
        { "Charged Bolt Sentry", AttackStyle::trap, 8.f, 3 },
        { "Shock Field", AttackStyle::spot, 6.f, 3 }, { "Fire Trauma", AttackStyle::spot, 6.f, 2 },
    };
    switch (character_class) {
    case d2d::d2s::kAmazon: return kAmazon;
    case d2d::d2s::kSorceress: return kSorceress;
    case d2d::d2s::kNecromancer: return kNecromancer;
    case d2d::d2s::kPaladin: return kPaladin;
    case d2d::d2s::kBarbarian: return kBarbarian;
    case d2d::d2s::kDruid: return kDruid;
    default: return kAssassin;
    }
}

const std::vector<Buff>& buffs_of(int character_class) {
    // She stays till she falls. For a third of the mana, and hers is 62 at level 30, she was learned and never called.
    static const std::vector<Buff> kAmazon{ { "Valkyrie", 6, true } };
    static const std::vector<Buff> kSorceress{ { "Frozen Armor", 110 } };
    static const std::vector<Buff> kNecromancer{ { "Bone Armor", 45 }, { "Clay Golem", 120 } };
    static const std::vector<Buff> kPaladin{ { "Holy Shield", 25 } };
    static const std::vector<Buff> kBarbarian{ { "Battle Command", 10 }, { "Battle Orders", 30 }, { "Shout", 20 } };
    static const std::vector<Buff> kDruid{ { "Cyclone Armor", 5, true }, { "Oak Sage", 5, true }, { "Summon Grizzly", 5, true }, { "Hurricane", 1, true } };
    // Of the first two, which put each other out, the one Fighter::wants_fade says.
    static const std::vector<Buff> kAssassin{ { "Quickness", 5, true }, { "Fade", 5, true }, { "Shadow Master", 120 } };
    switch (character_class) {
    case d2d::d2s::kAmazon: return kAmazon;
    case d2d::d2s::kSorceress: return kSorceress;
    case d2d::d2s::kNecromancer: return kNecromancer;
    case d2d::d2s::kPaladin: return kPaladin;
    case d2d::d2s::kBarbarian: return kBarbarian;
    case d2d::d2s::kDruid: return kDruid;
    default: return kAssassin;
    }
}

namespace {

// d2d's own (game.exe has no offline party): whether what kills with lightning is near: a Lightning Enchanted boss, a
// council member, Mephisto or a Gloam. In fights at Travincal and with Mephisto a third of the dead fell to it.
bool lightning_near(const d2d::game::World& world) {
    namespace ids = d2d::rules::monster_ids;
    constexpr float kBoltReach = 14.f;          // cells
    const auto& player = world.actor->player;
    return std::ranges::any_of(world.fight.monsters, [&](const auto& monster) {
        return monster.alive() && monster.align == 0 && std::hypot(monster.unit.x - player.x, monster.unit.y - player.y) <= kBoltReach
            && (std::ranges::contains(monster.mods, d2d::rules::umod::lightning) || ids::is_council(monster.type) || monster.type == ids::kMephisto
                || world.game_data->monsters.types[std::size_t(monster.type)].ai_name == "WillOWisp");
    });
}

}  // namespace

int aura_for(const d2d::game::World& world, bool fighting) {
    const auto& character = world.actor->character;
    if (character.character_class != d2d::d2s::kPaladin) return -1;
    const auto& skills = world.game_data->skills;
    const auto& ids = skills.class_ids[std::size_t(d2d::d2s::kPaladin)];
    const auto learned = [&](std::string_view name) {
        const auto found = skills.by_name.find(std::string(name));
        if (found == skills.by_name.end()) return -1;
        const auto index = std::ranges::find(ids, found->second);
        return index != ids.end() && character.stats.skills[std::size_t(index - ids.begin())] > 0 ? found->second : -1;
    };
    if (!fighting)
        if (const int vigor = learned("Vigor"); vigor >= 0) return vigor;
    // What kills in the Chaos Sanctuary burns: the Venom Lords' Inferno and Diablo's fire.
    if (fighting && world.level && world.level->id == d2d::rules::level_ids::kChaosSanctuary)
        if (const int resist = learned("Resist Fire"); resist >= 0) return resist;
    if (fighting && lightning_near(world))
        if (const int resist = learned("Resist Lightning"); resist >= 0) return resist;
    if (learned("Blessed Hammer") >= 0)
        if (const int concentration = learned("Concentration"); concentration >= 0) return concentration;
    for (const std::string_view name : { "Holy Fire", "Might" })
        if (const int aura = learned(name); aura >= 0) return aura;
    return -1;
}

}  // namespace d2d::autopilot
