// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// Rooms released at a tick's end (sweep_idle_rooms) lay their level again,
// which stamps every door and object as its preset left it. One opened (or a
// barricade broken) since is open again before anything moves: its footprint
// is out of the grid after every tick (World::reopen_doors). Needs the game
// data; SKIPs without it.

#include <character.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <rules.hpp>
#include <world.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>

namespace filesystem = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* mpq_dir = std::getenv("D2_MPQ_DIR");
    if (!mpq_dir || !filesystem::exists(filesystem::path(mpq_dir) / "d2data.mpq")) { std::puts("SKIP: no d2data.mpq (D2_MPQ_DIR)"); return D2D_TEST_SKIPPED; }
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    auto data = load_game_data(mpq_dir, patch ? filesystem::path(patch) : filesystem::path{}, 0x1234);
    if (!data || data->town.id != 1) { std::puts("FAIL: load_game_data failed"); return 1; }

    d2d::rules::Rng rng(7);
    constexpr int kBarbarian = 4;
    auto made = new_character(*data, kBarbarian, "Opener", false, true, rng);
    Character character;
    character.character_class = kBarbarian;
    character.name = "Opener";
    character.header = made.header;
    character.stats = made.stats;
    character.items = made.items;
    World world(&*data, -1, -1);
    world.enter(character);
    std::uint32_t now_ms = 1000 * kTickMs;
    const auto tick = [&] { world.tick({}, now_ms + kTickMs, now_ms); now_ms += kTickMs; };
    tick();

    // Out of town, so the town's rooms are released and the Moor, next to it, is laid again.
    const auto* moor = data->level(d2d::rules::level_ids::kBloodMoor);
    if (!moor) { std::puts("FAIL: no Blood Moor"); return 1; }
    const auto [mid_x, mid_y] = moor->nearest_free(float(moor->ds1.width()) / 2, float(moor->ds1.height()) / 2);
    world.arrive(moor, mid_x, mid_y, "a test");
    tick();

    // An object solid as it was placed and open in another mode, put in that mode.
    int opened = -1, open_mode = -1;
    for (std::size_t index = 0; index < moor->npcs.size() && opened < 0; ++index) {
        const auto& object = moor->npcs[index];
        if (object.root != "objects" || object.stamp == 0 || object.size_x <= 0 || object.size_y <= 0 || !(object.collision >> mode_index(object.mode) & 1)) continue;
        for (int mode = 0; mode < 8 && opened < 0; ++mode)
            if (!(object.collision >> mode & 1)) { opened = int(index); open_mode = mode; }
    }
    if (opened < 0) { std::puts("FAIL: no object that opens on the Blood Moor"); return 1; }
    const auto& object = moor->npcs[std::size_t(opened)];
    const auto cell = std::size_t(int(object.y * 5)) * std::size_t(moor->ds1.width() * 5) + std::size_t(int(object.x * 5));
    if (!(moor->walk[cell] & object.stamp)) { std::puts("FAIL: the object isn't in the grid to start with"); return 1; }
    world.set_door_mode(opened, open_mode, now_ms);
    const auto open = [&] { return (moor->walk[cell] & object.stamp) == 0; };
    if (!open()) { std::puts("FAIL: opened, it still stands in the grid"); return 1; }

    const auto lays = moor->lays;
    int blocked = 0;
    for (int frames = 0; frames < 400; ++frames) {
        tick();
        if (!open()) ++blocked;
    }
    if (moor->lays == lays) { std::puts("FAIL: the Moor wasn't laid again: nothing checked"); return 1; }
    if (blocked) { std::printf("FAIL: the open object blocked after %d of 400 ticks\n", blocked); return 1; }
    std::printf("OK: open through %u lays\n", moor->lays - lays);

    // From the level next door too: a hero in the Barracks was shut in by the cloister's door on their shared edge.
    const auto* plains = data->level(d2d::rules::level_ids::kColdPlains);
    if (!plains) { std::puts("FAIL: no Cold Plains"); return 1; }
    const auto [far_x, far_y] = plains->nearest_free(float(plains->ds1.width()) / 2, float(plains->ds1.height()) / 2);
    world.arrive(plains, far_x, far_y, "a test");
    const auto left_at = moor->lays;
    for (int frames = 0; frames < 400; ++frames) {
        tick();
        if (!open()) ++blocked;
    }
    if (world.level != plains || moor->lays == left_at) { std::puts("FAIL: the Moor wasn't laid again from next door: nothing checked"); return 1; }
    if (blocked) { std::printf("FAIL: seen from next door the open object blocked after %d of 400 ticks\n", blocked); return 1; }
    std::printf("OK: open from next door through %u lays\n", moor->lays - left_at);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_sweep_doors: %s\n", error.what());
    return 1;
}
