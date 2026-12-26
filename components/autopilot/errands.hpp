// SPDX-License-Identifier: GPL-3.0-or-later
// What to do next in the story: one errand at a time, read off the quest
// words, the quest records and the items carried, so a save picked up
// anywhere goes on from there (tests/quests_d2d.py plays the same steps).
#pragma once

#include <world.hpp>

#include <functional>
#include <string_view>

namespace d2d::autopilot {

struct Errand {
    enum class Kind {
        none,
        talk,             // to `npc` on `level`: every quest line it has
        reach,            // set foot on `level`
        clear,            // kill what's on `level`
        kill,             // `monster` (a MonStats row, or kSuperUnique + a SuperUniques row)
        operate,          // object `object` (objects.txt Id), or the one with `operate`
        pick,             // the item `code` off the floor
        use,              // the item `code` carried
        cube,             // the Cube's Transmute with what `code` is made of
        orifice,          // the Horadric Staff into the true tomb's wall
        orb,              // Khalim's Will against the Compelling Orb
        forge,            // the soulstone and the hammer at the Hellforge
        caravan,          // `npc` takes the party to the next act
        wait,             // the game is about to bring something at `object`
        level_up,         // to character level `count`
        next_difficulty,
        previous_difficulty,
        finished,
    };
    Kind kind = Kind::none;
    std::string_view label;      // the HUD's
    int quest = 0;               // its quest word
    int level = 0, npc = -1, object = -1, operate = -1, monster = -1, count = 0;
    std::string_view code;
    bool optional = false;       // given up on, the story still goes on
};

// The furthest act the character has been to in this difficulty (0..4): the
// story's, wherever it went back to for experience.
[[nodiscard]] int story_act(const d2d::game::World& world);

// The story's next errand. `skip`: errands given up on this game.
[[nodiscard]] Errand next_errand(const d2d::game::World& world, const std::function<bool(const Errand&)>& skip);

// The way through Diablo and Baal alone, the story aside: a farming run's.
[[nodiscard]] Errand diablo_errand(const d2d::game::World& world);
[[nodiscard]] Errand baal_errand(const d2d::game::World& world);

// Where to gain levels at character level `level` in `difficulty`, the story
// at `act`: the hardest level that suits it there or before. `cleared`: done
// this game, or no good. 0: nothing left.
[[nodiscard]] int grind_level(int difficulty, int act, int level, const std::function<bool(int)>& cleared);

// Whether nobody can go home: from the Ancients' altar till the party's off the Summit.
[[nodiscard]] bool no_way_home(const d2d::game::World& world);
// Whether `level` is in the Worldstone Keep and its door still shut to the party's lead.
[[nodiscard]] bool keep_shut(const d2d::game::World& world, int level);

[[nodiscard]] bool carries(const d2d::game::World& world, std::string_view code);

}  // namespace d2d::autopilot
