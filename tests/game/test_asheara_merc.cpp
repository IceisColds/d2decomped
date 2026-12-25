// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// Asheara's free mercenary for the Gidbinn (FUN_005b9240 -> FUN_00579180, quests-act1.md "Kashya's reward"): one for
// who has none, nothing with one already, in LoD a dead one too.

#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <merc.hpp>
#include <quests.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    using Blade = d2d::rules::BladeQuest;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    set_map_seed(*data, seed, 0);
    const auto* docks = data->level(d2d::rules::level_ids::kKurastDocks);
    assert(docks);
    constexpr int kIronWolf = 359;               // Hireling.txt Class
    enum class Had { none, live, dead };
    for (const Had had : { Had::none, Had::live, Had::dead }) {
        d2d::rules::Rng rng(seed);
        auto fresh = new_character(*data, d2d::d2s::kSorceress, "Hero", false, true, rng);
        Character character;
        character.name = "Hero";
        character.character_class = d2d::d2s::kSorceress;
        character.header = std::move(fresh.header);
        character.header.merc_seed = had == Had::none ? 0 : 77;
        character.header.merc_type = 0;                      // a rogue
        character.header.merc_dead = had == Had::dead;
        character.stats = fresh.stats;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        World world(&*data, -1, -1);
        world.enter(character);
        world.arrive(docks, docks->start.first, docks->start.second, "Kurast Docks");
        d2d::rules::quest::set(world.quests(), Blade::kQuest, 6);
        world.hire_list(2);                                  // the talk rolls it (World::tick)
        world.act3_said(Blade::kAsheara, Blade::kAshearaMerc);
        const auto& header = world.lead().character.header;
        const auto* row = d2d::rules::hireling_row(data->rules, header.expansion(), int(header.merc_type), 20);
        std::printf("had %d: mercenary class %d, dead %d\n", int(had), row ? row->cls : -1, int(header.merc_dead));
        std::fflush(stdout);
        assert(d2d::rules::quest::bit(world.quests(), Blade::kQuest, 7));
        assert(row && header.merc_seed != 0 && (row->cls == kIronWolf) == (had == Had::none) && header.merc_dead == (had == Had::dead));
        assert(world.lead().merc.has_value() == (had != Had::dead));
    }
    std::puts("OK: a free mercenary only for who has none");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_asheara_merc: %s\n", error.what());
    return 1;
}
