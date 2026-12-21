// SPDX-License-Identifier: GPL-3.0-or-later
// Per-class leveling and endgame skill plans. Names are Skills.txt names
// the rest of the repo already uses (Fire Bolt, Might, Teleport, ...).
// When GameData is missing, next_skill_index walks the plan by saved
// skill bytes in order.
#include "autopilot.hpp"

#include <d2s.hpp>
#include <skills.hpp>

#include <algorithm>
#include <string>

namespace d2d::autopilot {

namespace {

const std::vector<SkillPlan>& leveling_plan(int character_class) {
    static const std::vector<SkillPlan> kAmazon{
        { "Magic Arrow", 1 }, { "Jab", 4 }, { "Inner Sight", 1 }, { "Power Strike", 8 },
        { "Charged Strike", 10 }, { "Lightning Strike", 10 }, { "Lightning Fury", 20 },
    };
    static const std::vector<SkillPlan> kSorceress{
        { "Fire Bolt", 6 }, { "Warmth", 1 }, { "Charged Bolt", 4 }, { "Static Field", 1 },
        { "Fire Ball", 10 }, { "Teleport", 1 }, { "Meteor", 10 }, { "Fire Mastery", 10 },
        { "Frozen Orb", 10 }, { "Cold Mastery", 5 },
    };
    static const std::vector<SkillPlan> kNecromancer{
        { "Teeth", 4 }, { "Bone Armor", 1 }, { "Raise Skeleton", 8 }, { "Skeleton Mastery", 8 },
        { "Corpse Explosion", 8 }, { "Amplify Damage", 1 }, { "Bone Spear", 10 },
    };
    static const std::vector<SkillPlan> kPaladin{
        { "Might", 1 }, { "Sacrifice", 4 }, { "Holy Fire", 8 }, { "Zeal", 8 },
        { "Holy Shield", 1 }, { "Blessed Hammer", 10 }, { "Concentration", 10 },
        { "Vigor", 1 }, { "Redemption", 1 },
    };
    static const std::vector<SkillPlan> kBarbarian{
        { "Bash", 4 }, { "Howl", 1 }, { "Double Swing", 6 }, { "Stun", 1 },
        { "Leap", 1 }, { "Concentrate", 10 }, { "Battle Orders", 8 }, { "Whirlwind", 10 },
    };
    static const std::vector<SkillPlan> kDruid{
        { "Firestorm", 4 }, { "Raven", 1 }, { "Molten Boulder", 6 }, { "Oak Sage", 1 },
        { "Fissure", 8 }, { "Hurricane", 8 }, { "Tornado", 10 }, { "Cyclone Armor", 1 },
    };
    static const std::vector<SkillPlan> kAssassin{
        { "Fire Blast", 6 }, { "Claw Mastery", 1 }, { "Psychic Hammer", 1 }, { "Burst of Speed", 1 },
        { "Shock Web", 6 }, { "Charged Bolt Sentry", 8 }, { "Lightning Sentry", 10 },
        { "Death Sentry", 10 }, { "Fade", 1 },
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
    static const std::vector<SkillPlan> kAmazon{
        { "Lightning Fury", 20 }, { "Charged Strike", 20 }, { "Lightning Strike", 20 },
        { "Pierce", 5 }, { "Penetrate", 5 }, { "Critical Strike", 5 }, { "Valkyrie", 1 },
    };
    static const std::vector<SkillPlan> kSorceress{
        { "Frozen Orb", 20 }, { "Cold Mastery", 10 }, { "Fire Ball", 20 }, { "Meteor", 20 },
        { "Fire Mastery", 10 }, { "Teleport", 1 }, { "Static Field", 1 }, { "Warmth", 1 },
        { "Frozen Armor", 1 },
    };
    static const std::vector<SkillPlan> kNecromancer{
        { "Raise Skeleton", 20 }, { "Skeleton Mastery", 20 }, { "Corpse Explosion", 20 },
        { "Bone Spear", 20 }, { "Bone Armor", 5 }, { "Amplify Damage", 1 }, { "Decrepify", 1 },
    };
    static const std::vector<SkillPlan> kPaladin{
        { "Blessed Hammer", 20 }, { "Concentration", 20 }, { "Holy Shield", 10 },
        { "Vigor", 5 }, { "Redemption", 1 }, { "Holy Bolt", 1 }, { "Blessed Aim", 5 },
    };
    static const std::vector<SkillPlan> kBarbarian{
        { "Whirlwind", 20 }, { "Battle Orders", 20 }, { "Weapon Mastery", 10 },
        { "Shout", 5 }, { "Battle Command", 1 }, { "Berserk", 1 },
    };
    static const std::vector<SkillPlan> kDruid{
        { "Tornado", 20 }, { "Hurricane", 20 }, { "Cyclone Armor", 10 }, { "Oak Sage", 5 },
        { "Twister", 5 }, { "Raven", 1 },
    };
    static const std::vector<SkillPlan> kAssassin{
        { "Lightning Sentry", 20 }, { "Death Sentry", 20 }, { "Shock Web", 10 },
        { "Charged Bolt Sentry", 10 }, { "Burst of Speed", 1 }, { "Fade", 1 },
        { "Shadow Master", 1 }, { "Claw Mastery", 5 },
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

int saved_points(const Snapshot& snap, int index) {
    if (index < 0 || index >= 30) return 0;
    return int(snap.skills[std::size_t(index)]);
}

}  // namespace

std::vector<SkillPlan> skill_plan(int character_class, bool endgame) {
    return endgame ? endgame_plan(character_class) : leveling_plan(character_class);
}

int skill_id_named(const Snapshot& snap, std::string_view name) {
    if (!snap.game_data) return -1;
    const auto found = snap.game_data->skills.by_name.find(std::string(name));
    return found == snap.game_data->skills.by_name.end() ? -1 : found->second;
}

int class_skill_index(const Snapshot& snap, std::string_view name) {
    const int skill_id = skill_id_named(snap, name);
    if (skill_id < 0 || !snap.game_data) return -1;
    const int cls = std::clamp(snap.character_class, 0, 6);
    const auto& ids = snap.game_data->skills.class_ids[std::size_t(cls)];
    for (std::size_t index = 0; index < ids.size(); ++index)
        if (ids[index] == skill_id) return int(index);
    return -1;
}

int next_skill_index(const Snapshot& snap, bool endgame) {
    if (snap.skill_points <= 0) return -1;
    const auto& plan = endgame ? endgame_plan(snap.character_class) : leveling_plan(snap.character_class);
    int fallback = 0;
    for (const auto& step : plan) {
        int index = class_skill_index(snap, step.name);
        if (index < 0) index = fallback;
        if (saved_points(snap, index) < step.want) return index;
        ++fallback;
    }
    return -1;
}

int next_stat(const Snapshot& snap) {
    if (snap.stat_points <= 0) return -1;
    // Meet a modest Strength / Dexterity floor for gear, then Vitality.
    // Casters put a few points into Energy until mana keeps up.
    const int want_str = 40 + snap.level;
    const int want_dex = 30 + snap.level / 2;
    if (snap.strength < want_str) return 0;
    if (snap.dexterity < want_dex) return 2;
    const bool caster = snap.character_class == d2d::d2s::kSorceress
        || snap.character_class == d2d::d2s::kNecromancer;
    if (caster && snap.energy < 40 + snap.level) return 1;
    return 3;
}

int combat_skill(const Snapshot& snap) {
    const bool endgame = snap.level >= 24;
    const auto& plan = endgame ? endgame_plan(snap.character_class) : leveling_plan(snap.character_class);
    for (auto step = plan.rbegin(); step != plan.rend(); ++step) {
        const int skill_id = skill_id_named(snap, step->name);
        if (skill_id < 0) continue;
        const int index = class_skill_index(snap, step->name);
        if (index >= 0 && saved_points(snap, index) <= 0) continue;
        if (snap.game_data) {
            if (const auto* row = snap.game_data->skills.get(skill_id); row && (row->passive || row->aura))
                continue;
        }
        return skill_id;
    }
    return 0;
}

int aura_skill(const Snapshot& snap) {
    if (snap.character_class != d2d::d2s::kPaladin) return -1;
    const std::string_view name = snap.level >= 24 ? "Concentration" : (snap.level >= 6 ? "Holy Fire" : "Might");
    const int skill_id = skill_id_named(snap, name);
    if (skill_id < 0) return -1;
    const int index = class_skill_index(snap, name);
    if (index >= 0 && saved_points(snap, index) <= 0) return -1;
    return skill_id;
}

}  // namespace d2d::autopilot
