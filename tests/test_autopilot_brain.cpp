// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <autopilot.hpp>
#include <d2s_items.hpp>
#include <protocol.hpp>

#include <cassert>
#include <cstdio>
#include <exception>
#include <utility>
#include <variant>

int main() try {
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
    brain.set_farm_target("mephisto");
    assert(brain.status().farm_target == "mephisto");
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

    std::printf("autopilot brain: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_brain: %s\n", error.what());
    return 1;
}
