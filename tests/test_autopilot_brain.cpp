// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <autopilot.hpp>
#include <d2s_items.hpp>
#include <protocol.hpp>

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <string_view>
#include <utility>
#include <variant>

int main() try {
    // A boss across the lava is given up once he has lost no more life for three minutes, however often he heals.
    {
        d2d::autopilot::Stalemate stalemate;
        const auto lasts = [&](int monster, std::int64_t life, bool apart, int ticks, float off = 10.f) {
            for (int tick = 0; tick < ticks; ++tick)
                if (stalemate.over(monster, life, apart, off)) return false;
            return true;
        };
        assert(lasts(7, 1000, true, 4000));
        assert(lasts(7, 900, true, 4000));          // lower: worth going on
        assert(lasts(7, 1000, true, 400));          // healed: that's no new low
        assert(!lasts(7, 950, true, 400));
        assert(lasts(8, 1000, true, 4000));         // another one
        assert(lasts(8, 1000, false, 20000));       // where he can be walked up to it doesn't count
        assert(lasts(8, 1000, true, 20000, 40.f));  // nor on the way to him
        assert(!lasts(8, 1000, true, 600));
    }

    using namespace d2d::autopilot;
    Brain brain;
    Snapshot snap;
    snap.level = 3;
    snap.max_life = 50;
    snap.life = 50;
    snap.max_mana = 20;
    snap.mana = 20;
    snap.in_town = true;
    snap.level_id = 1;
    snap.act = 0;
    auto idle = brain.tick(snap);
    assert(idle.commands.empty());
    assert(!brain.enabled());

    brain.set_enabled(true);
    auto town = brain.tick(snap);
    assert(brain.enabled());
    assert(!town.commands.empty() || town.status.objective != "Off");

    brain.set_build(Build::endgame);
    brain.new_game();
    assert(brain.status().build == Build::endgame);
    brain.toggle();
    brain.toggle();
    assert(brain.status().build == Build::endgame);
    brain.set_paused(true);
    auto paused = brain.tick(snap);
    assert(paused.commands.empty());
    assert(paused.status.paused);

    brain.set_paused(false);
    brain.set_mode(Mode::farming);
    // Hell's story done, a party goes on with Baal unless the player picked something, and a hero alone with the Countess.
    assert(d2d::autopilot::farm_after_story(brain.status(), 5) == "baal");
    assert(d2d::autopilot::farm_after_story(brain.status(), 1) == "countess");
    brain.set_farm_target("mephisto");
    assert(brain.status().farm_target == "mephisto");
    assert(d2d::autopilot::farm_after_story(brain.status(), 5) == "mephisto");
    brain.cycle_farm_target();
    assert(brain.status().farm_target != "mephisto");

    snap.in_town = false;
    snap.level_id = 2;
    snap.life = 5;
    snap.max_life = 50;
    ItemView tome;
    tome.code = "tbk";
    snap.items.push_back(std::move(tome));
    auto chicken = brain.tick(snap);
    assert(chicken.status.chickens >= 1);
    bool saw_portal = false;
    for (const auto& command : chicken.commands)
        if (std::holds_alternative<d2d::game::cmd::UseSkill>(command)) saw_portal = true;
    assert(saw_portal || chicken.action != ClientAction::none);

    // Hell farming can start healing before a second hit brings an
    // endgame hero down to the emergency exit. Story thresholds stay put.
    {
        Snapshot hurt;
        hurt.level = 90;
        hurt.difficulty = 2;
        hurt.max_life = 100;
        hurt.life = 80;
        hurt.in_town = false;
        auto& potion = hurt.items.emplace_back();
        potion.code = "hp5";
        potion.location = d2d::d2s::item_location::kBelt;
        potion.slot = 0;
        Brain farmer;
        farmer.set_enabled(true);
        farmer.set_mode(Mode::farming);
        const auto drinks = [](const Decision& decision) {
            for (const auto& command : decision.commands)
                if (std::holds_alternative<d2d::game::cmd::UseBelt>(command)) return true;
            return false;
        };
        const auto early = farmer.tick(hurt);
        assert(drinks(early));
        Brain story;
        story.set_enabled(true);
        const auto steady = story.tick(hurt);
        assert(!drinks(steady));
        hurt.life = 26;
        const auto danger = farmer.tick(hurt);
        assert(danger.action == ClientAction::save_and_restart);
    }

    snap.dead = true;
    snap.life = 0;
    auto dead = brain.tick(snap);
    assert(!dead.commands.empty());
    assert(std::holds_alternative<d2d::game::cmd::Resurrect>(dead.commands.front()));
    assert(brain.status().deaths >= 1);


    // The Decision Inspector: every tick writes the objective, state, reasons and next action from the live snapshot.
    {
        const auto reason = [](const DecisionTrace& trace, std::string_view label) -> const DecisionReason* {
            for (const auto& reason : trace.reasons)
                if (reason.label == label) return &reason;
            return nullptr;
        };
        Brain watcher;
        Snapshot view;
        view.level = 78;
        view.difficulty = 2;
        view.max_life = 100;
        view.life = 100;
        view.max_mana = 50;
        view.mana = 50;
        view.in_town = true;
        view.level_id = 1;
        auto off = watcher.tick(view);
        assert(off.status.decision.state == "Off");
        assert(off.status.decision.next_action.find("F10") != std::string::npos);

        watcher.set_enabled(true);
        watcher.set_mode(Mode::farming);
        watcher.set_farm_target("mephisto");
        constexpr int inventory = d2d::d2s::item_panel::kInventory;
        view.items = { { .panel = inventory, .code = "tbk" },
                       { .panel = d2d::d2s::item_panel::kStash, .code = "tbk", .quantity = 20 } };
        auto in_town_tick = watcher.tick(view);
        assert(in_town_tick.status.decision.state == "Town Run" || in_town_tick.status.decision.state == "Shopping");
        assert(!in_town_tick.status.decision.history.empty());

        const auto* empty = reason(in_town_tick.status.decision, "Town portal scrolls");
        assert(empty && empty->value == "0");
        view.items.front().quantity = 7;
        view.items.push_back({ .panel = inventory, .code = "tsc" });
        view.items.push_back({ .location = d2d::d2s::item_location::kBelt, .code = "rvs" });
        auto stocked = watcher.tick(view);
        const auto* scrolls = reason(stocked.status.decision, "Town portal scrolls");
        const auto* potions = reason(stocked.status.decision, "Healing potions");
        assert(scrolls && scrolls->value == "8");
        assert(potions && potions->value == "0");
        view.items.clear();

        // Emergency exit with no potions available.
        view.in_town = false;
        view.level_id = 102;
        view.life = 20;
        auto retreat = watcher.tick(view);
        const DecisionTrace& trace = retreat.status.decision;
        assert(retreat.status.phase == Phase::chicken);
        assert(trace.state == "Emergency exit");
        assert(trace.tone == Tone::critical);
        const DecisionReason* life = reason(trace, "Life below threshold");
        assert(life && life->value == "20%" && life->severity == Severity::critical);
        const auto* limit = reason(trace, "Exit threshold");
        assert(limit && limit->value == "30%");
        const DecisionReason* rejuvs = reason(trace, "Rejuvenation potions");
        assert(rejuvs && rejuvs->value == "0" && rejuvs->severity == Severity::caution);
        const DecisionReason* healing = reason(trace, "Healing potions");
        assert(healing && healing->value == "0" && healing->severity == Severity::critical);
        assert(trace.next_action == "Leave the game and start a new one");
        // Recent states: oldest first, the current one last, no repeats of the same state in a row.
        assert(trace.history.size() >= 2 && trace.history.size() <= kDecisionHistory);
        assert(trace.history.back().state == "Emergency exit");
        for (std::size_t i = 1; i < trace.history.size(); ++i) assert(trace.history[i].state != trace.history[i - 1].state);
        const std::size_t steps = trace.history.size();
        auto again = watcher.tick(view);
        assert(again.status.decision.history.size() == steps);   // same state: no new step

        watcher.set_paused(true);
        assert(watcher.status().decision.state == "Paused");
        assert(watcher.status().decision.next_action.find("Resume") != std::string::npos);
        auto paused_tick = watcher.tick(view);
        assert(paused_tick.status.decision.state == "Paused");
        assert(paused_tick.status.decision.history.back().state == "Paused");
        watcher.set_paused(false);

        view.dead = true;
        view.life = 0;
        auto dead_tick = watcher.tick(view);
        assert(dead_tick.status.decision.state == "Recovering");
        assert(dead_tick.status.decision.history.back().state == "Recovering");
        assert(dead_tick.status.decision.history.size() <= kDecisionHistory);
    }

    std::printf("autopilot brain: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_brain: %s\n", error.what());
    return 1;
}
