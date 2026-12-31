// SPDX-License-Identifier: GPL-3.0-or-later
// The Decision Inspector: after each tick, reads what the brain decided and
// the live state it decided from, and writes it in plain words into
// Status::decision: the objective, the state, the factors behind it, the
// next action, and the last few states. It only reads; nothing here steers
// the bot. docs/autopilot.md "Decision Inspector".
#include "autopilot.hpp"
#include "gear.hpp"

#include <character.hpp>
#include <d2s_items.hpp>
#include <level.hpp>
#include <level_ids.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace d2d::autopilot {

namespace {

namespace place = d2d::d2s::item_location;

constexpr float kNearReach = 14.f;        // cells: what's "nearby" for the inspector
constexpr int kLowResist = 50;           // a resistance under this is worth a caution
constexpr int kBadResist = 20;           // and under this, critical
constexpr int kLowMana = 30;

int percent(std::int64_t part, std::int64_t whole) { return int(part * 100 / std::max<std::int64_t>(whole, 1)); }

std::string pct(int value) { return std::format("{}%", value); }

struct Supplies {
    int healing = 0, mana_potions = 0, rejuvs = 0, scrolls = 0;
};

Supplies carried(const Snapshot& snap) {
    Supplies result;
    for (const auto& item : snap.items) {
        if (item.location != place::kBelt &&
            !(item.location == place::kStored && item.panel == d2d::d2s::item_panel::kInventory)) continue;
        if (item.code == "tsc") ++result.scrolls;
        else if (item.code == "tbk") result.scrolls += std::max(0, item.quantity);
        else if (is_rejuv(item.code)) ++result.rejuvs;
        else if (is_healing(item.code)) ++result.healing;
        else if (is_mana(item.code)) ++result.mana_potions;
    }
    return result;
}

std::string level_title(const Snapshot& snap, int level) {
    if (!snap.game_data || level <= 0) return {};
    const auto found = snap.game_data->level_titles.find(level);
    return found == snap.game_data->level_titles.end() ? std::string() : found->second;
}

// What's around the hero: hostiles, and the champions, uniques and their minions among them.
struct Nearby { int monsters = 0, elites = 0; bool boss = false; };

Nearby nearby_monsters(const d2d::game::World& world) {
    Nearby around;
    const auto& player = world.actor->player;
    for (const auto& monster : world.fight.monsters) {
        if (!monster.alive() || monster.align != 0 || !monster.targetable()) continue;
        if (std::hypot(monster.unit.x - player.x, monster.unit.y - player.y) > kNearReach) continue;
        ++around.monsters;
        if (monster.boss != d2d::rules::Boss::none) ++around.elites;
        const auto type = std::size_t(monster.type);
        if (world.game_data && type < world.game_data->monsters.types.size() && world.game_data->monsters.types[type].boss_column) around.boss = true;
    }
    return around;
}

// The lowest of fire, lightning, cold and poison resistance, as the character panel counts it.
std::pair<std::string_view, int> weakest_resist(const d2d::game::World& world) {
    const auto& res = world.actor->character.panel.res;   // fire, cold, lightning, poison
    constexpr std::string_view names[] = { "Fire resistance", "Cold resistance", "Lightning resistance", "Poison resistance" };
    std::size_t worst = 0;
    for (std::size_t k = 1; k < 4; ++k)
        if (res[k] < res[worst]) worst = k;
    return { names[worst], int(res[worst]) };
}

Severity resist_severity(int value) { return value < kBadResist ? Severity::critical : value < kLowResist ? Severity::caution : Severity::normal; }

bool shopping_word(std::string_view objective) {
    return objective == "Shopping" || objective == "Smith" || objective == "Gambling";
}

}  // namespace

void DecisionTrace::remember() {
    if (!history.empty() && history.back().state == state) {
        history.back().objective = objective;
        return;
    }
    if (history.size() >= kDecisionHistory) history.erase(history.begin());
    history.push_back({ state, objective });
}

void Brain::inspect(const Snapshot& snap, bool rescuing) {
    DecisionTrace trace;
    const Status& status = status_;
    const bool world_known = snap.world != nullptr && snap.world->level != nullptr && snap.world->actor != nullptr && !snap.world->players.empty();

    // --- Objective: the errand in hand, not the chore of the moment ("Back to town", "Shopping").
    const auto difficulty = std::string(difficulty_label(snap.difficulty));
    std::string goal(errand_.label);
    if (errand_.kind == Errand::Kind::level_up && errand_.count > 0) goal = std::format("Level up to {}", errand_.count);
    else if (errand_.kind == Errand::Kind::clear && !goal.empty() && !goal.starts_with("Clear"))
        goal = goal.starts_with("The ") ? "Clear " + goal : "Clear the " + goal;
    const bool farm_goal = status.mode == Mode::farming && !farm_locked_;
    if (!status.enabled) trace.objective = "Autopilot is off";
    else if (goal.empty()) trace.objective = status.objective.empty() || status.objective == "Starting" ? "Choosing the next errand" : status.objective;
    else if (errand_.kind == Errand::Kind::clear || errand_.kind == Errand::Kind::level_up) trace.objective = goal;
    else if (farm_goal || errand_.kind == Errand::Kind::kill) trace.objective = difficulty + " " + goal;
    else trace.objective = goal;

    // --- Live metrics.
    const int life = percent(snap.life, snap.max_life), mana = percent(snap.mana, snap.max_mana);
    const int leave_at = exit_life(snap.difficulty);
    const int retreat_at = retreat_life(snap.difficulty);
    const auto [healing, mana_potions, rejuvs, scrolls] = carried(snap);
    const Nearby around = world_known ? nearby_monsters(*snap.world) : Nearby{};

    // --- State.
    const std::string_view chore = status.objective;
    const bool rescue = chore == "Rescue" || rescuing;
    if (!status.enabled) { trace.state = "Off"; trace.tone = Tone::idle; }
    else if (status.paused) { trace.state = "Paused"; trace.tone = Tone::caution; }
    else if (phase_ == Phase::chicken) { trace.state = "Emergency exit"; trace.tone = Tone::critical; }
    else if (phase_ == Phase::restart) { trace.state = "New Game"; trace.tone = Tone::caution; }
    else if (rescue) { trace.state = "Rescuing"; trace.tone = Tone::caution; }
    else if (snap.dead || phase_ == Phase::recover) { trace.state = "Recovering"; trace.tone = Tone::critical; }
    else if (going_home_ && fleeing_) { trace.state = "Retreating"; trace.tone = Tone::critical; }
    else if (going_home_) { trace.state = "Town Run"; trace.tone = Tone::caution; }
    else if (snap.in_town && phase_ == Phase::town) {
        trace.state = shopping_word(chore) ? "Shopping" : "Town Run";
        trace.tone = Tone::busy;
    } else if (phase_ == Phase::combat) { trace.state = "Fighting"; trace.tone = Tone::good; }
    else if (phase_ == Phase::loot) { trace.state = "Looting"; trace.tone = Tone::good; }
    else if (phase_ == Phase::travel) { trace.state = "Traveling"; trace.tone = Tone::busy; }
    else if (snap.in_town) { trace.state = "Town Run"; trace.tone = Tone::busy; }
    else if (phase_ == Phase::farm) { trace.state = "Farming"; trace.tone = Tone::good; }
    else if (phase_ == Phase::quest) {
        const bool there = errand_.level <= 0 || !world_known || snap.world->level->id == errand_.level;
        trace.state = there ? "Running" : "Traveling";
        trace.tone = Tone::busy;
    } else { trace.state = "Running"; trace.tone = Tone::busy; }
    const std::string& state = trace.state;

    // --- Reasons: the factors that bear on this decision, most telling first.
    const auto add = [&](std::string label, std::string value, Severity severity = Severity::normal) {
        trace.reasons.push_back({ std::move(label), std::move(value), severity });
    };
    const auto add_life = [&](bool with_threshold) {
        if (with_threshold && life <= retreat_at)
            add("Life below threshold", pct(life),
                life <= leave_at ? Severity::critical : Severity::caution);
        else
            add("Life", pct(life), life <= leave_at ? Severity::critical : life <= retreat_at ? Severity::caution : Severity::normal);
    };
    const auto add_near = [&] {
        if (!world_known) return;
        add("Nearby elites", std::to_string(around.elites), around.elites >= 3 ? Severity::critical : around.elites >= 1 ? Severity::caution : Severity::normal);
        add("Nearby monsters", std::to_string(around.monsters), around.monsters >= 8 ? Severity::caution : Severity::normal);
    };
    const auto add_resist = [&] {
        if (!world_known) return;
        const auto [name, value] = weakest_resist(*snap.world);
        add(std::string(name), pct(value), resist_severity(value));
    };
    const auto add_rejuvs = [&] { add("Rejuvenation potions", std::to_string(rejuvs), rejuvs == 0 && life <= retreat_at ? Severity::caution : Severity::normal); };
    const auto add_healing = [&] { add("Healing potions", std::to_string(healing), healing == 0 ? Severity::critical : healing < 2 ? Severity::caution : Severity::normal); };
    const auto add_mana_potions = [&] { add("Mana potions", std::to_string(mana_potions), mana_potions == 0 ? Severity::caution : Severity::normal); };
    const auto add_mana = [&] { add("Mana", pct(mana), mana <= kLowMana ? Severity::caution : Severity::normal); };
    const auto add_merc = [&] {
        if (!snap.merc_hired) return;
        add("Mercenary", snap.merc_dead ? "Dead" : "Alive", snap.merc_dead ? Severity::caution : Severity::normal);
    };
    const auto add_bag = [&] {
        if (!world_known) return;
        const int free = free_cells(*snap.world);
        add("Free inventory cells", std::to_string(free), free < 8 ? Severity::caution : Severity::normal);
    };
    const auto add_portals = [&] {
        add("Town portal scrolls", std::to_string(scrolls), scrolls == 0 ? Severity::caution : Severity::normal);
    };

    if (state == "Off") {
        add("Autopilot", "Off");
        add("Character level", std::to_string(snap.level));
        add("Difficulty", difficulty);
    } else if (state == "Paused") {
        add_life(false);
        add_near();
        add("Mode", status.mode == Mode::farming ? "Farming" : "Leveling");
    } else if (state == "Recovering") {
        add("Life", "0%", Severity::critical);
        add("Deaths", std::to_string(status.deaths), Severity::caution);
        add_merc();
    } else if (state == "Retreating" || state == "Emergency exit") {
        const bool exiting = phase_ == Phase::chicken;
        add_life(true);
        add(exiting ? "Exit threshold" : "Retreat threshold", pct(exiting ? leave_at : retreat_at));
        if (!exiting) add_portals();
        add_rejuvs();
        add_healing();
        add_resist();
        add_near();
    } else if (state == "Town Run" || state == "Shopping") {
        if (!snap.in_town) add_life(false);
        if (!chore.empty() && chore != "Back to town" && snap.in_town) add("Town chore", std::string(chore));
        else if (!snap.in_town) add("Heading for", level_title(snap, town_of_act(snap.act)).empty() ? "Town" : level_title(snap, town_of_act(snap.act)));
        add_healing();
        add_mana_potions();
        add_portals();
        add_bag();
        add_merc();
        if (snap.in_town) add("Gold", std::to_string(snap.gold));
    } else if (state == "Fighting") {
        add_life(false);
        add_mana();
        if (world_known) {
            add("Nearby monsters", std::to_string(around.monsters), around.monsters >= 8 ? Severity::caution : Severity::normal);
            add("Nearby elites", std::to_string(around.elites), around.elites >= 3 ? Severity::critical : around.elites >= 1 ? Severity::caution : Severity::normal);
        }
        add_healing();
        add_resist();
        add_merc();
    } else if (state == "Looting") {
        add_life(false);
        add_bag();
        if (world_known) add("Nearby monsters", std::to_string(around.monsters));
        add_healing();
    } else {
        // Traveling, Running, Farming, New Game, Rescuing.
        add_life(false);
        add_mana();
        add_near();
        add_healing();
        add_resist();
        add_merc();
    }

    // --- Next action.
    const std::string goal_level = level_title(snap, errand_.level);
    const std::string toward = goal_level.empty() ? (goal.empty() ? std::string("the objective") : goal) : goal_level;
    if (state == "Off") trace.next_action = "Press Start or F10 to let the bot play";
    else if (state == "Paused") trace.next_action = "Wait until resumed (Resume or F11)";
    else if (state == "Recovering") trace.next_action = "Resurrect in town, then start a new game for the corpse";
    else if (state == "Rescuing") trace.next_action = rescuing ? "Wait for a party member to revive you" : "Guard the fallen hero";
    else if (phase_ == Phase::chicken) trace.next_action = "Leave the game and start a new one";
    else if (state == "Retreating") trace.next_action = "Return to town and replenish supplies";
    else if (state == "New Game") trace.next_action = status.objective.empty() ? "Start a new game" : std::string(status.objective) + ": start a new game";
    else if (state == "Town Run" && !snap.in_town) trace.next_action = "Return to town and replenish supplies";
    else if (state == "Shopping") trace.next_action = "Buy potions and supplies, then head back out";
    else if (state == "Town Run") trace.next_action = chore == "Stash" ? "Stash and sell what isn't needed, then head back out"
                                                    : "Finish the town chores, then head back out";
    else if (state == "Fighting") {
        if (around.boss) trace.next_action = "Fight the nearby boss";
        else if (around.elites > 0) trace.next_action = "Engage the nearby elites";
        else trace.next_action = "Engage the nearby pack";
    } else if (state == "Looting") trace.next_action = "Pick up the loot nearby";
    else if (state == "Traveling") trace.next_action = "Travel to " + toward;
    else if (state == "Farming") trace.next_action = "Continue the run: " + (goal.empty() ? std::string(farm_name(status.farm_target)) : goal);
    else if (errand_.kind == Errand::Kind::clear) trace.next_action = "Clear " + toward + " and finish the quest";
    else if (errand_.kind == Errand::Kind::kill) trace.next_action = "Find and kill " + (goal.empty() ? std::string("the target") : goal);
    else if (errand_.kind == Errand::Kind::talk) trace.next_action = "Talk to the quest giver: " + goal;
    else if (!goal.empty()) trace.next_action = "Carry on with: " + goal;
    else trace.next_action = "Choose the next errand";

    // --- Recent states: a new step whenever the state changes.
    trace.history = std::move(status_.decision.history);
    trace.remember();
    status_.decision = std::move(trace);
}

}  // namespace d2d::autopilot
