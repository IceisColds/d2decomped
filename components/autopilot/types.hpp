// SPDX-License-Identifier: GPL-3.0-or-later
// Autopilot snapshot, status and the commands one tick wants.
#pragma once

#include <gamedata.hpp>
#include <protocol.hpp>
#include <quests.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace d2d::autopilot {

enum class Mode { leveling, farming };
enum class Phase {
    idle, town, travel, combat, loot, quest, chicken, recover, farm, restart
};

enum class ClientAction { none, save_and_restart, save_and_exit };

enum class ItemFate { keep, stash, sell, wear, belt, drink, identify };

struct MonsterView {
    int id = -1, type = -1, hit_points = 0, align = 0;
    float x = 0, y = 0;
    bool boss = false;
};

struct NpcView {
    int index = -1, hc_idx = -1, object_id = 0, operate_fn = 0;
    float x = 0, y = 0;
    bool door = false;
};

struct WarpView {
    float x = 0, y = 0;
    int destination = 0;
};

struct GroundView {
    int id = -1, gold = 0, quality = 2;
    float x = 0, y = 0;
    std::string code;
    bool identified = false, socketed = false;
};

struct ItemView {
    int id = -1, quality = 2, location = 0, slot = 0, panel = 0, sockets = 0, durability = 0, max_durability = 0, ilvl = 0;
    std::string code;
    bool identified = false, socketed = false, ethereal = false, runeword = false;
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
    bool store_open = false, waypoint_open = false;
    int store_npc = -1, store_hc_idx = -1;
    std::int64_t life = 1, max_life = 1, mana = 1, max_mana = 1;
    std::int64_t strength = 0, dexterity = 0, energy = 0, vitality = 0;
    std::int64_t stat_points = 0, skill_points = 0, gold = 0;
    std::array<std::uint8_t, 30> skills{};
    d2d::rules::QuestBits quests{};
    std::vector<MonsterView> monsters;
    std::vector<NpcView> npcs;
    std::vector<WarpView> warps;
    std::vector<GroundView> ground;
    std::vector<ItemView> items;
    std::vector<StoreGood> store;
    std::vector<std::pair<float, float>> portals;
    int town_portal_skill = 220;     // travel.cpp: Town Portal skill 220
    int identify_skill = -1;
    int left_skill = 0, right_skill = 0;
    const d2d::game::GameData* game_data = nullptr;
};

struct Status {
    Mode mode = Mode::leveling;
    Phase phase = Phase::idle;
    bool enabled = false, paused = false;
    int difficulty = 0, character_level = 1, runs = 0, deaths = 0, chickens = 0;
    int notable_stashed = 0;
    std::string objective = "Off";
    std::string farm_target = "countess";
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
