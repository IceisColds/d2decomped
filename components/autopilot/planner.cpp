// SPDX-License-Identifier: GPL-3.0-or-later
// Progression: mandatory and high-value optional quests, in the order a
// character can finish them. Quest words and NPC rows from quests.hpp /
// quests_act3.hpp / quests_act4.hpp / quests_act5.hpp.
#include "autopilot.hpp"

#include <level_ids.hpp>
#include <monster_ids.hpp>
#include <quests.hpp>
#include <quests_act3.hpp>
#include <quests_act4.hpp>
#include <quests_act5.hpp>

#include <array>

namespace d2d::autopilot {

namespace {

struct QuestStep {
    int quest = 0;
    std::string_view name;
    int level_id = 0;
    int talk_npc = -1;
    int min_level = 1;
    bool optional = false;
};

// In call / play order. Optional rows are taken when the previous
// mandatory quest of that act is done and the character meets min_level.
inline constexpr std::array kSteps{
    QuestStep{ d2d::rules::DenQuest::kQuest, "Den of Evil", d2d::rules::level_ids::kDenOfEvil, d2d::rules::monster_ids::kAkara, 2, true },
    QuestStep{ d2d::rules::BurialQuest::kQuest, "Blood Raven", d2d::rules::level_ids::kBurialGrounds, d2d::rules::monster_ids::kKashya, 4, false },
    QuestStep{ d2d::rules::CainQuest::kQuest, "Rescue Cain", d2d::rules::level_ids::kTristram, d2d::rules::monster_ids::kAkara, 6, true },
    QuestStep{ d2d::rules::ToolsQuest::kQuest, "Tools of the Trade", d2d::rules::level_ids::kBarracks, d2d::rules::monster_ids::kCharsi, 8, false },
    QuestStep{ d2d::rules::TowerQuest::kQuest, "Forgotten Tower", d2d::rules::level_ids::kTowerCellarLevel5, -1, 8, true },
    QuestStep{ d2d::rules::AndyQuest::kQuest, "Andariel", d2d::rules::level_ids::kCatacombsLevel4, d2d::rules::monster_ids::kWarriv, 12, false },
    QuestStep{ d2d::rules::RadamentQuest::kQuest, "Radament", d2d::rules::level_ids::kSewersLevel3, d2d::rules::monster_ids::kAtma, 14, true },
    QuestStep{ d2d::rules::HoradricStaffQuest::kQuest, "Horadric Staff", d2d::rules::level_ids::kHallsOfTheDeadLevel3, d2d::rules::monster_ids::kCainAct2, 15, false },
    QuestStep{ d2d::rules::TaintedSunQuest::kQuest, "Tainted Sun", d2d::rules::level_ids::kClawViperTempleLevel2, d2d::rules::monster_ids::kDrognan, 16, false },
    QuestStep{ d2d::rules::ArcaneQuest::kQuest, "Arcane Sanctuary", d2d::rules::level_ids::kArcaneSanctuary, d2d::rules::monster_ids::kDrognan, 17, false },
    QuestStep{ d2d::rules::SummonerQuest::kQuest, "Summoner", d2d::rules::level_ids::kArcaneSanctuary, -1, 17, false },
    QuestStep{ d2d::rules::SevenTombsQuest::kQuest, "Duriel", d2d::rules::level_ids::kDurielsLair, d2d::rules::monster_ids::kMeshif, 18, false },
    QuestStep{ d2d::rules::LamEsenQuest::kQuest, "Lam Esen's Tome", d2d::rules::level_ids::kLowerKurast, d2d::rules::monster_ids::kAlkor, 20, true },
    QuestStep{ d2d::rules::KhalimQuest::kQuest, "Khalim's Will", d2d::rules::level_ids::kTravincal, d2d::rules::monster_ids::kCainAct3, 20, false },
    QuestStep{ d2d::rules::BladeQuest::kQuest, "Blade of the Old Religion", d2d::rules::level_ids::kFlayerJungle, d2d::rules::monster_ids::kOrmus, 21, false },
    QuestStep{ d2d::rules::GoldenBirdQuest::kQuest, "Golden Bird", d2d::rules::level_ids::kKurastDocks, d2d::rules::monster_ids::kAlkor, 20, true },
    QuestStep{ d2d::rules::BlackenedTempleQuest::kQuest, "Blackened Temple", d2d::rules::level_ids::kTravincal, d2d::rules::monster_ids::kOrmus, 21, false },
    QuestStep{ d2d::rules::GuardianQuest::kQuest, "Mephisto", d2d::rules::level_ids::kDuranceOfHateLevel3, d2d::rules::monster_ids::kOrmus, 22, false },
    QuestStep{ d2d::rules::IzualQuest::kQuest, "Izual", d2d::rules::level_ids::kPlainsOfDespair, -1, 24, true },
    QuestStep{ d2d::rules::HellforgeQuest::kQuest, "Hellforge", d2d::rules::level_ids::kRiverOfFlame, -1, 24, false },
    QuestStep{ d2d::rules::TerrorQuest::kQuest, "Diablo", d2d::rules::level_ids::kChaosSanctuary, -1, 25, false },
    QuestStep{ d2d::rules::SiegeQuest::kQuest, "Siege on Harrogath", d2d::rules::level_ids::kBloodyFoothills, d2d::rules::monster_ids::kLarzuk, 26, false },
    QuestStep{ d2d::rules::RescueQuest::kQuest, "Rescue on Mount Arreat", d2d::rules::level_ids::kFrigidHighlands, -1, 26, false },
    QuestStep{ d2d::rules::PrisonQuest::kQuest, "Prison of Ice", d2d::rules::level_ids::kFrozenRiver, d2d::rules::monster_ids::kMalah, 27, true },
    QuestStep{ d2d::rules::BetrayalQuest::kQuest, "Betrayal of Harrogath", d2d::rules::level_ids::kHallsOfVaught, -1, 28, false },
    QuestStep{ d2d::rules::RiteQuest::kQuest, "Rite of Passage", d2d::rules::level_ids::kArreatSummit, -1, 28, false },
    QuestStep{ d2d::rules::EveQuest::kQuest, "Baal", d2d::rules::level_ids::kThroneOfDestruction, -1, 28, false },
};

const QuestStep* step_of(int quest) {
    for (const auto& step : kSteps)
        if (step.quest == quest) return &step;
    return nullptr;
}

}  // namespace

bool quest_done(const d2d::rules::QuestBits& bits, int quest) {
    return d2d::rules::quest::bit(bits, quest, 0);
}

int next_quest(const Snapshot& snap) {
    for (const auto& step : kSteps) {
        if (quest_done(snap.quests, step.quest)) continue;
        if (step.optional && snap.level < step.min_level) continue;
        if (!step.optional && snap.level + 4 < step.min_level) continue;
        return step.quest;
    }
    return 0;
}

std::string_view quest_name(int quest) {
    if (const auto* step = step_of(quest)) return step->name;
    return "Baal";
}

int quest_level(int quest) {
    if (const auto* step = step_of(quest)) return step->level_id;
    return d2d::rules::level_ids::kThroneOfDestruction;
}

int quest_talk_npc(int quest) {
    if (const auto* step = step_of(quest)) return step->talk_npc;
    return -1;
}

int readiness_level(int difficulty, int act) {
    static constexpr int kNormal[] = { 12, 18, 22, 25, 30 };
    static constexpr int kNightmare[] = { 40, 45, 50, 55, 60 };
    static constexpr int kHell[] = { 70, 75, 78, 80, 85 };
    const int clamped_act = act < 0 ? 0 : act > 4 ? 4 : act;
    if (difficulty >= 2) return kHell[clamped_act];
    if (difficulty == 1) return kNightmare[clamped_act];
    return kNormal[clamped_act];
}

int farm_level_for(int difficulty, int act) {
    (void)difficulty;
    switch (act) {
    case 0: return d2d::rules::level_ids::kTristram;
    case 1: return d2d::rules::level_ids::kAncientTunnels;
    case 2: return d2d::rules::level_ids::kLowerKurast;
    case 3: return d2d::rules::level_ids::kChaosSanctuary;
    default: return d2d::rules::level_ids::kBloodyFoothills;
    }
}

}  // namespace d2d::autopilot
