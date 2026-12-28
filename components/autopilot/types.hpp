// SPDX-License-Identifier: GPL-3.0-or-later
// Autopilot snapshot, status and the commands one tick wants.
#pragma once

#include <gamedata.hpp>
#include <protocol.hpp>
#include <quests.hpp>

#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace d2d::game { struct World; }

namespace d2d::autopilot {

enum class Build { automatic, leveling, endgame };

enum class Mode { leveling, farming };
enum class Phase {
    idle, town, travel, combat, loot, quest, chicken, recover, farm, restart
};

// What the client does after the tick: a new game on the same map, or one in
// the next difficulty.
enum class ClientAction { none, save_and_restart, next_difficulty, previous_difficulty };

enum class ItemFate { keep, stash, sell, wear, belt, drink, identify };

struct NpcView {
    int index = -1, hc_idx = -1, object_id = 0, operate_fn = 0;
    float x = 0, y = 0;
    bool door = false;
};

struct ItemView {
    int id = -1, quality = 2, location = 0, slot = 0, panel = 0, sockets = 0, durability = 0, max_durability = 0, ilvl = 0;
    std::string code;
    bool identified = false, socketed = false, ethereal = false, runeword = false;
    int quantity = 0;
};

struct StoreGood {
    int id = -1;
    std::string code;
};

struct Snapshot {
    int character_class = 0, level = 1, difficulty = 0, act = 0;
    int level_id = 1;
    float x = 0, y = 0;
    bool dead = false, in_town = false, walking = false, running = false;
    bool merc_alive = false, merc_hired = false, merc_dead = false;
    bool store_open = false;
    int store_npc = -1, store_hc_idx = -1;
    std::int64_t life = 1, max_life = 1, mana = 1, max_mana = 1;
    std::int64_t strength = 0, dexterity = 0, energy = 0, vitality = 0;
    std::int64_t stat_points = 0, skill_points = 0, gold = 0;
    std::array<std::uint8_t, 30> skills{};
    d2d::rules::QuestBits quests{};
    std::vector<NpcView> npcs;
    std::vector<ItemView> items;
    std::vector<StoreGood> store;
    const d2d::game::GameData* game_data = nullptr;
    // The game itself, for what needs the map and the monsters: the walk, the
    // fight, the errands. Null in a test's made-up snapshot.
    d2d::game::World* world = nullptr;
};


// The Decision Inspector (docs/autopilot.md "Decision Inspector"): what the
// brain decided on its last tick, why, and what it does next, in plain words.
enum class Severity { normal, caution, critical };
enum class Tone { idle, good, busy, caution, critical };

// One live factor behind the decision: "Life below threshold" / "34%".
struct DecisionReason {
    std::string label, value;
    Severity severity = Severity::normal;
};

// A state the brain was in, and the objective it was on then.
struct DecisionStep {
    std::string state, objective;
};

struct DecisionTrace {
    std::string objective = "Autopilot is off";
    std::string state = "Off";
    Tone tone = Tone::idle;
    std::vector<DecisionReason> reasons;     // most telling first
    std::string next_action = "Press Start or F10 to let the bot play";
    void remember();
    std::vector<DecisionStep> history;        // the last states, oldest first, the current one last
};
inline constexpr std::size_t kDecisionHistory = 5;

struct Status {
    Build build = Build::automatic;
    Mode mode = Mode::leveling;
    Phase phase = Phase::idle;
    bool enabled = false, paused = false;
    int difficulty = 0, character_level = 1, runs = 0, deaths = 0, chickens = 0;
    int notable_stashed = 0;
    std::string objective = "Off";
    std::string farm_target = "countess";
    bool farm_picked = false;        // the player chose farm_target
    DecisionTrace decision;          // the Decision Inspector's, filled every tick
};

struct Decision {
    std::vector<d2d::game::Command> commands;
    ClientAction action = ClientAction::none;
    Status status;
};

[[nodiscard]] std::string_view mode_label(Mode mode, bool paused, bool enabled);
[[nodiscard]] std::string_view difficulty_label(int difficulty);
[[nodiscard]] std::string_view phase_label(Phase phase);

}  // namespace d2d::autopilot
