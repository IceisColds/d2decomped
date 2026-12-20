// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Headless World run: the brain issues native commands and the player
// moves or attacks. Needs the game data.
#include <autopilot.hpp>
#include <character.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <quests.hpp>
#include <quests_act5.hpp>
#include <world.hpp>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* mpq_dir = std::getenv("D2_MPQ_DIR");
    const char* home = std::getenv("HOME");
    const fs::path data_dir = mpq_dir ? fs::path(mpq_dir) : fs::path(home ? home : "") / "Workspace/private/diablo2";
    if (!fs::exists(data_dir / "d2data.mpq")) {
        std::printf("SKIP: no d2data.mpq in %s\n", data_dir.string().c_str());
        return D2D_TEST_SKIPPED;
    }
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    auto data = load_game_data(data_dir, patch ? fs::path(patch) : fs::path{}, 0x1234);
    assert(data);
    const auto* town = data->level(d2d::rules::level_ids::kRogueEncampment);
    const auto* moor = data->level(d2d::rules::level_ids::kBloodMoor);
    assert(town && moor);

    d2d::rules::Rng rng(11);
    auto made = new_character(*data, 3, "Pilot", false, true, rng);
    Character character;
    character.character_class = 3;
    character.name = "Pilot";
    character.header = made.header;
    character.stats = made.stats;
    character.items = made.items;
    character.panel = panel_stats(*data, character.header, character.items, character.stats);

    World world(&*data, -1, -1);
    world.enter(character);
    auto leveling = d2d::autopilot::snapshot_from(world);
    leveling.skill_points = 1;
    assert(d2d::autopilot::next_skill_index(leveling, false) == d2d::autopilot::class_skill_index(leveling, "Might"));
    assert(d2d::autopilot::next_skill_index(leveling, false) >= 0);
    // Manual plans direct unspent points even before the automatic switch.
    leveling.level = 18;
    const int early = d2d::autopilot::next_skill_index(leveling, false);
    const int late = d2d::autopilot::next_skill_index(leveling, true);
    assert(early >= 0 && late >= 0 && early != late);
    for (const auto build : { d2d::autopilot::Build::leveling, d2d::autopilot::Build::endgame }) {
        d2d::autopilot::Brain chosen;
        chosen.set_enabled(true);
        chosen.set_build(build);
        const auto turn = chosen.tick(leveling);
        assert(!turn.commands.empty());
        const auto* point = std::get_if<cmd::SkillPoint>(&turn.commands.front());
        assert(point && point->skill == (build == d2d::autopilot::Build::leveling ? early : late));
    }
    // A vendor can offer the same upgrade again after a sale. Buy one
    // piece per visit, then close so the bot can equip it before comparing.
    {
        auto& lead = world.lead();
        lead.character.stats.values[d2d::d2s::kGoldBank] = 100000;
        lead.store.npc = 0;
        auto& cap = lead.store.tabs.front().emplace_back();
        cap.code = "cap";
        cap.id = 1001;
        cap.identified = true;
        cap.quality = 2;
        cap.defense = 10;
        d2d::autopilot::TownMemory visit;
        d2d::autopilot::Status status;
        const auto shopping = d2d::autopilot::snapshot_from(world);
        for (int tick = 0; tick < 2; ++tick) {
            d2d::autopilot::Decision decision;
            const bool finished = d2d::autopilot::tick_town(visit, shopping, status, decision);
            assert(!finished && decision.commands.size() == 1);
            if (tick == 0) assert(std::holds_alternative<cmd::Buy>(decision.commands.front()));
            else assert(std::holds_alternative<cmd::CloseTrade>(decision.commands.front()));
        }
        lead.store = {};
        lead.character.stats.values[d2d::d2s::kGoldBank] = 0;
    }
    {
        auto& header = world.lead().character.header;
        const auto before = header.difficulty;
        header.difficulty = { 0, 0, 0x80 };
        d2d::rules::quest::set(header.quests[2], d2d::rules::EveQuest::kQuest, 0);
        const auto story = d2d::autopilot::next_errand(world, [](const auto&) { return false; });
        assert(story.kind == d2d::autopilot::Errand::Kind::finished);
        const auto run = d2d::autopilot::farm_errand(world, "countess", {}, {});
        assert(run.kind == d2d::autopilot::Errand::Kind::kill && run.level == d2d::rules::level_ids::kTowerCellarLevel5);
        header.difficulty = before;
        d2d::rules::quest::set(header.quests[2], d2d::rules::EveQuest::kQuest, 0, false);
    }
    world.arrive(moor, float(moor->ds1.width()) / 2, float(moor->ds1.height()) / 2, "autopilot test");

    d2d::autopilot::Brain brain;
    brain.set_enabled(true);
    const float start_x = float(world.lead().player.x), start_y = float(world.lead().player.y);
    int issued = 0;
    std::uint32_t now_ms = 60 * kTickMs;
    for (int tick = 0; tick < 250; ++tick, now_ms += kTickMs) {
        const auto snap = d2d::autopilot::snapshot_from(world);
        const auto decision = brain.tick(snap);
        std::vector<Order> orders;
        for (const auto& command : decision.commands) {
            orders.push_back({ world.lead().id, command });
            ++issued;
        }
        world.tick(orders, now_ms + kTickMs, now_ms);
    }
    const float moved = std::abs(float(world.lead().player.x) - start_x) + std::abs(float(world.lead().player.y) - start_y);
    std::printf("autopilot world: issued %d commands, moved %.2f, objective %s\n",
                issued, double(moved), std::string(brain.status().objective).c_str());
    assert(issued > 0);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_world: %s\n", error.what());
    return 1;
}
