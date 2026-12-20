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
#include <world.hpp>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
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
