// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A Barbarian who leveled before his plan put Battle Orders first is worth Akara's reset (d2d's own), once: spent
// again, or by the plan from level 24 on, the points are where a reset would put them.

#include <autopilot.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <initializer_list>
#include <utility>

using namespace d2d::autopilot;

namespace {

int points(const Snapshot& snap, const char* name) { return int(snap.skills[std::size_t(class_skill_index(snap, name))]); }

void spend(Snapshot& snap, bool endgame) {
    for (int next = next_skill_index(snap, endgame); next >= 0; next = next_skill_index(snap, endgame)) {
        ++snap.skills[std::size_t(next)];
        --snap.skill_points;
    }
}

}  // namespace

int main() try {
    namespace fs = std::filesystem;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    const auto data = d2d::game::load_game_data(root, patch ? fs::path(patch) : fs::path{}, 4660);
    assert(data);
    const auto hero = [&](int character_class, int level) {
        Snapshot snap;
        snap.game_data = &*data;
        snap.character_class = character_class;
        snap.level = level;
        return snap;
    };

    auto barbarian = hero(d2d::d2s::kBarbarian, 40);
    for (const auto& [name, count] : { std::pair{ "Bash", 12 }, std::pair{ "Howl", 1 }, std::pair{ "Shout", 1 }, std::pair{ "Stun", 1 }, std::pair{ "Concentrate", 20 },
                                       std::pair{ "Iron Skin", 2 }, std::pair{ "Battle Orders", 5 } })
        barbarian.skills[std::size_t(class_skill_index(barbarian, name))] = std::uint8_t(count);
    assert(gains_by_reset(barbarian));
    barbarian.skills = {};
    barbarian.skill_points = 42;
    spend(barbarian, true);
    assert(points(barbarian, "Battle Orders") == 17 && points(barbarian, "Battle Command") == 1);     // one a level from 24 on
    assert(!gains_by_reset(barbarian));

    // From level 1 by the plans he never wants one, nor does an Amazon.
    for (const int character_class : { int(d2d::d2s::kBarbarian), int(d2d::d2s::kAmazon) }) {
        auto grown = hero(character_class, 1);
        for (int level = 2; level <= 60; ++level) {
            grown.level = level;
            ++grown.skill_points;
            spend(grown, level >= kEndgameLevel);
            const bool wants = gains_by_reset(grown);
            assert(!wants);
        }
    }
    // One who leveled before the plan had Lightning Fury does.
    auto amazon = hero(d2d::d2s::kAmazon, 60);
    for (const auto& [name, count] : { std::pair{ "Jab", 1 }, std::pair{ "Power Strike", 18 }, std::pair{ "Charged Strike", 20 }, std::pair{ "Lightning Strike", 20 } })
        amazon.skills[std::size_t(class_skill_index(amazon, name))] = std::uint8_t(count);
    const bool sooner = gains_by_reset(amazon);
    assert(sooner);
    // A Necromancer who came to Hell without Decrepify wants one there, not before; with a point in it, no more.
    auto necromancer = hero(d2d::d2s::kNecromancer, 70);
    for (const auto& [name, count] : { std::pair{ "Teeth", 20 }, std::pair{ "Corpse Explosion", 1 }, std::pair{ "Bone Spear", 20 }, std::pair{ "Bone Armor", 3 },
                                       std::pair{ "Bone Wall", 1 }, std::pair{ "Clay Golem", 1 }, std::pair{ "Bone Spirit", 20 }, std::pair{ "Bone Prison", 1 } })
        necromancer.skills[std::size_t(class_skill_index(necromancer, name))] = std::uint8_t(count);
    const bool before = gains_by_reset(necromancer);
    necromancer.difficulty = 2;
    const bool in_hell = gains_by_reset(necromancer);
    assert(!before && in_hell);
    necromancer.skills = {};
    necromancer.skill_points = 67;
    spend(necromancer, true);
    const bool again = gains_by_reset(necromancer);
    assert(points(necromancer, "Decrepify") == 3 && !again);

    std::printf("autopilot reset plans: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_reset_plans: %s\n", error.what());
    return 1;
}
