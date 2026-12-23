// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// A mercenary's run at a foe ends in melee as its attack think has it (FUN_005e5050's FUN_00622c40, merc-ai.md: the
// units' distance within MonStats2 MeleeRng + 1). Every whole subtile round a foe that holds its ground, the guard
// comes on and strikes; five off it used to run on the spot for good. Needs the data.

#include <ai.hpp>
#include <ai/units.hpp>
#include <character.hpp>
#include <character_store.hpp>
#include <fight.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <monsters.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* mpq_dir = std::getenv("D2_MPQ_DIR");
    if (!mpq_dir || !fs::exists(fs::path(mpq_dir) / "d2data.mpq")) { std::puts("SKIP: no d2data.mpq (D2_MPQ_DIR)"); return D2D_TEST_SKIPPED; }
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    auto data = load_game_data(mpq_dir, patch ? fs::path(patch) : fs::path{}, 0x1234);
    assert(data);
    if (!data->patched) { std::puts("SKIP: needs the 1.14d data (D2_PATCH_INSTALLER)"); return D2D_TEST_SKIPPED; }

    d2d::rules::Rng rng(7);
    auto made = new_character(*data, 1, "Owner", false, true, rng);
    Character character;
    character.character_class = 1;
    character.name = "Owner";
    character.header = made.header;
    character.header.merc_seed = 77;
    character.header.merc_type = 7;                         // Act 2's, Defiance: nothing of its aura hurts
    character.stats = made.stats;
    character.items = made.items;
    character.expansion = true;
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    World world(&*data, -1, -1);
    world.enter(character);
    auto& actor = *world.actor;

    const auto* moor = data->level(d2d::rules::level_ids::kBloodMoor);
    assert(moor);
    // The middle of the first open ground, five cells across.
    float centre_x = -1, centre_y = -1;
    const auto is_open = [&](int cell_x, int cell_y) {
        for (int down = -13; down <= 13; ++down)
            for (int across = -13; across <= 13; ++across)
                if (moor->blocked(float(cell_x) + float(across) * 0.2f, float(cell_y) + float(down) * 0.2f, 0x1c09)) return false;
        return true;
    };
    for (int cell_y = 8; cell_y < moor->ds1.height() - 8 && centre_x < 0; ++cell_y)
        for (int cell_x = 8; cell_x < moor->ds1.width() - 8 && centre_x < 0; ++cell_x)
            if (is_open(cell_x, cell_y)) { centre_x = float(cell_x); centre_y = float(cell_y); }
    assert(centre_x > 0);
    world.arrive(moor, centre_x + 2.f, centre_y + 2.f, "the test");
    assert(actor.merc && actor.merc_npc && actor.merc_npc->id == "act2hire");

    int stuck = 0;
    std::uint32_t now = 1000;
    for (int down = -6; down <= 6; ++down)
        for (int across = -6; across <= 6; ++across) {
            if (std::max(std::abs(down), std::abs(across)) < 3) continue;
            world.fight.monsters.clear();
            const float foe_x = centre_x, foe_y = centre_y;
            world.fight.add_monster(make_monster(*data, 0, foe_x, foe_y, rng, 0, true, 1, moor->id), world.level);
            auto& merc = *actor.merc;
            merc.unit.x = foe_x + float(across) * 0.2f;
            merc.unit.y = foe_y + float(down) * 0.2f;
            merc.unit.path.clear();
            merc.mode = "NU";
            merc.mode_until = merc.next_act = now;
            actor.merc_target = -1;
            actor.merc_chase = false;
            bool swung = false;
            for (int tick = 0; tick < 150 && !swung; ++tick) {
                auto& foe = world.fight.monsters.front();
                foe.hit_points = 1000;
                foe.mode = "GH";                            // it holds its ground, busy with someone else
                foe.mode_until = now + 100000;
                merc.hit_points = 1000;
                world.tick({}, now + kTickMs, now);
                now += kTickMs;
                swung = merc.mode != "NU" && merc.mode != "WL" && merc.mode != "RN";
            }
            if (!swung) {
                ++stuck;
                std::printf("never strikes from %d,%d subtiles off: mode %s\n", across, down, std::string(merc.mode).c_str());
            }
        }
    std::printf("%d spots stuck\n", stuck);
    std::fflush(stdout);
    assert(stuck == 0);
    std::puts("OK: a guard comes up to a foe and strikes");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_merc_chase: %s\n", error.what());
    return 1;
}
