// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <autopilot.hpp>
#include <level_ids.hpp>
#include <quests.hpp>
#include <quests_act5.hpp>

#include <cassert>
#include <cstdio>
#include <exception>

int main() try {
    using namespace d2d::autopilot;
    Snapshot snap;
    snap.level = 1;
    snap.difficulty = 0;
    snap.act = 0;
    assert(next_quest(snap) == d2d::rules::DenQuest::kQuest || next_quest(snap) == d2d::rules::BurialQuest::kQuest);
    d2d::rules::quest::set(snap.quests, d2d::rules::DenQuest::kQuest, 0);
    snap.level = 5;
    assert(next_quest(snap) == d2d::rules::BurialQuest::kQuest);
    assert(quest_name(d2d::rules::BurialQuest::kQuest) == "Blood Raven");
    assert(quest_level(d2d::rules::AndyQuest::kQuest) == d2d::rules::level_ids::kCatacombsLevel4);
    assert(readiness_level(0, 0) == 12);
    assert(readiness_level(2, 4) == 85);
    d2d::rules::quest::set(snap.quests, d2d::rules::EveQuest::kQuest, 0);
    snap.difficulty = 2;
    snap.level = 90;
    for (int quest = 1; quest <= 0x28; ++quest) d2d::rules::quest::set(snap.quests, quest, 0);
    assert(next_quest(snap) == 0);
    std::printf("autopilot planner: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_planner: %s\n", error.what());
    return 1;
}
