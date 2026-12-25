// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// The Cube's Cow Portal (FUN_00594140) for a hero who was there when the Cow King died (quest 4's bit 10): refused, as
// game.exe has it, with cow_portal_again off; opened with it on (deviations.md #27), still once a game. Needs the
// 1.14d game data; SKIPs without it.

#include <character.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <quests.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* mpq_dir = std::getenv("D2_MPQ_DIR");
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    if (!mpq_dir || !fs::exists(fs::path(mpq_dir) / "d2data.mpq")) { std::puts("SKIP: no d2data.mpq (D2_MPQ_DIR)"); return D2D_TEST_SKIPPED; }
    auto loaded = load_game_data(mpq_dir, patch ? fs::path(patch) : fs::path{}, 0x1234);
    if (!loaded || !loaded->patched) { std::puts("SKIP: needs the 1.14d data (D2_PATCH_INSTALLER)"); return D2D_TEST_SKIPPED; }
    const auto& data = *loaded;
    d2d::rules::Rng rng{ 7 };
    Character character;
    auto made = new_character(data, d2d::d2s::kSorceress, "Milkmaid", false, true, rng);
    character.name = "Milkmaid";
    character.header = made.header;
    character.stats = made.stats;
    character.items = made.items;
    character.panel = panel_stats(data, character.header, character.items, character.stats);
    character.expansion = true;
    auto world = std::make_unique<World>(&data, -1, -1);
    world->enter(character);
    assert(world->cow_portal_again && world->level && world->level->id == d2d::rules::level_ids::kRogueEncampment);
    d2d::rules::quest::set(world->quests(), 0x28, 0);                                    // Baal's down
    d2d::rules::quest::set(world->quests(), d2d::rules::CainQuest::kQuest, 10);          // and so is the Cow King
    auto& items = world->actor->character.items;
    const auto in_cube = [](const d2d::d2s::Item& item) { return item.location == d2d::d2s::item_location::kStored && item.panel == d2d::d2s::item_panel::kCube; };
    std::uint32_t now = 1000;
    // Wirt's Leg and a Tome of Town Portal in the Cube, transmuted: what's left in it.
    const auto transmute = [&] {
        std::erase_if(items, in_cube);
        for (const char* code : { "leg", "tbk" }) {
            auto& part = items.emplace_back();
            part.code = code;
            part.location = d2d::d2s::item_location::kStored;
            part.panel = d2d::d2s::item_panel::kCube;
            part.column = part.code == "leg" ? 0 : 1;
            part.id = 7000 + part.column;
        }
        world->apply(cmd::Transmute{}, now += 1000);
        return std::ranges::count_if(items, in_cube);
    };
    const auto& portal = world->portal[World::kCowPortal];
    world->cow_portal_again = false;
    assert(transmute() == 2 && !portal.level);
    std::puts("OK: off, the Cow Portal is refused once the Cow King's dead");
    world->cow_portal_again = true;
    assert(transmute() == 0 && portal.level == world->level && world->portal[World::kCowPortal + 1].level->id == d2d::rules::level_ids::kMooMooFarm);
    std::puts("OK: on, it opens again");
    assert(transmute() == 2);
    std::puts("OK: once a game");
    return 0;
} catch (const std::exception& error) {
    std::printf("test_cow_portal: %s\n", error.what());
    return 1;
}
