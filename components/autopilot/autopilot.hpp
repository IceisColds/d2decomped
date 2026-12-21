// SPDX-License-Identifier: GPL-3.0-or-later
// Native autopilot brain: one tick reads a Snapshot and returns commands
// the World already understands (protocol.hpp). Off until enabled.
#pragma once

#include "types.hpp"

#include <world.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace d2d::autopilot {

[[nodiscard]] Snapshot snapshot_from(const d2d::game::World& world);

[[nodiscard]] bool quest_done(const d2d::rules::QuestBits& bits, int quest);
[[nodiscard]] int next_quest(const Snapshot& snap);
[[nodiscard]] std::string_view quest_name(int quest);
[[nodiscard]] int quest_level(int quest);
[[nodiscard]] int quest_talk_npc(int quest);
[[nodiscard]] int readiness_level(int difficulty, int act);
[[nodiscard]] int farm_level_for(int difficulty, int act);

struct SkillPlan {
    std::string_view name;
    int want = 1;
};
[[nodiscard]] std::vector<SkillPlan> skill_plan(int character_class, bool endgame);
[[nodiscard]] int next_skill_index(const Snapshot& snap, bool endgame);
[[nodiscard]] int next_stat(const Snapshot& snap);
[[nodiscard]] int skill_id_named(const Snapshot& snap, std::string_view name);
[[nodiscard]] int class_skill_index(const Snapshot& snap, std::string_view name);
[[nodiscard]] int combat_skill(const Snapshot& snap);
[[nodiscard]] int aura_skill(const Snapshot& snap);

[[nodiscard]] ItemFate item_fate(const ItemView& item, int character_level);
[[nodiscard]] bool is_potion(std::string_view code);
[[nodiscard]] bool is_healing(std::string_view code);
[[nodiscard]] bool is_mana(std::string_view code);
[[nodiscard]] bool is_rejuv(std::string_view code);
[[nodiscard]] int potion_count(const Snapshot& snap, bool healing);
[[nodiscard]] int belt_slot_for(const Snapshot& snap, bool healing, bool mana, bool rejuv);
[[nodiscard]] bool wants_upgrade(const ItemView& worn, const ItemView& found);

struct RunewordNeed {
    std::string_view name;
    std::vector<std::string_view> runes;
};
[[nodiscard]] std::vector<RunewordNeed> early_runewords();

[[nodiscard]] int healer_npc(int act);
[[nodiscard]] int repair_npc(int act);
[[nodiscard]] int potion_npc(int act);
[[nodiscard]] int identify_npc(int act);
[[nodiscard]] int hire_npc(int act);
[[nodiscard]] int town_of_act(int act);

[[nodiscard]] int next_hop(int from_level, int to_level);
[[nodiscard]] const NpcView* find_npc(const Snapshot& snap, int hc_idx);
[[nodiscard]] const NpcView* find_operate(const Snapshot& snap, int operate_fn);
[[nodiscard]] const WarpView* find_warp(const Snapshot& snap, int destination);
[[nodiscard]] const MonsterView* nearest_hostile(const Snapshot& snap);
[[nodiscard]] float distance_cells(float from_x, float from_y, float to_x, float to_y);

[[nodiscard]] std::string_view farm_name(std::string_view key);
[[nodiscard]] int farm_level(std::string_view key);
[[nodiscard]] std::string_view next_farm_target(std::string_view key);
[[nodiscard]] std::vector<std::string_view> farm_targets();

// One stay in town: each chore runs once, and a vendor window stays
// open until shopping is done so it cannot flash open and closed.
struct TownMemory {
    bool in_visit = false;
    bool healed = false;
    bool shopped = false;
    bool identified = false;
    bool stashed = false;
    bool repaired = false;
    bool sold = false;
    bool hired = false;
    bool respecced = false;
    bool shop_failed = false;
    int shop_opens = 0;
    int wait_ticks = 0;
    int last_item_count = -1;
    int buys_without_gain = 0;
};

void reset_town(TownMemory& town);
[[nodiscard]] bool town_has_code(const Snapshot& snap, std::string_view code);
// True when the visit's chores are done and the brain may leave town.
[[nodiscard]] bool tick_town(TownMemory& town, const Snapshot& snap, Status& status, Decision& decision);

class Brain {
public:
    void set_enabled(bool enabled);
    void set_paused(bool paused);
    void set_mode(Mode mode);
    void set_farm_target(std::string_view key);
    void toggle();
    void toggle_pause();
    void cycle_mode();
    void cycle_farm_target();
    void note_run();
    [[nodiscard]] bool enabled() const { return status_.enabled; }
    [[nodiscard]] bool paused() const { return status_.paused; }
    [[nodiscard]] const Status& status() const { return status_; }
    [[nodiscard]] Decision tick(const Snapshot& snap);

private:
    Status status_{};
    Phase phase_ = Phase::idle;
    int stuck_ticks_ = 0;
    int recoveries_ = 0;
    int last_level_ = -1;
    float last_x_ = 0, last_y_ = 0;
    bool was_dead_ = false;
    bool farm_cleared_ = false;
    int farm_ticks_ = 0;
    TownMemory town_{};
    bool shop_failed_outing_ = false;
};

}  // namespace d2d::autopilot
