// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A hero alone in Normal (d2d's own: game.exe has no autopilot): three close calls send him back for a level in Act 3,
// but not in Act 4.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <monsters.hpp>
#include <quests.hpp>
#include <quests_act3.hpp>
#include <quests_act4.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    namespace areas = d2d::rules::level_ids;
    using d2d::autopilot::ClientAction;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660, kNormal = 0;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    set_map_seed(*data, seed, kNormal);
    // In the act the header has, with every quest up to `last` done but `open`.
    const auto after_setbacks = [&](int act, int field, int last, int open) {
        auto fresh = new_character(*data, d2d::d2s::kSorceress, "Alone", false, true, rng);
        Character character;
        character.name = "Alone";
        character.character_class = d2d::d2s::kSorceress;
        character.header = std::move(fresh.header);
        character.header.difficulty = { std::uint8_t(0x80 | act), 0, 0 };
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        for (int quest = 1; quest <= last; ++quest)
            if (quest != open) d2d::rules::quest::set(character.header.quests[kNormal], quest, 0);
        auto& stats = character.stats.values;
        stats[d2d::d2s::kLevel] = 26;
        stats[d2d::d2s::kGold] = 100000;
        stats[d2d::d2s::kMaxLife] = stats[d2d::d2s::kLife] = 300 << 8;
        stats[d2d::d2s::kMaxMana] = stats[d2d::d2s::kMana] = 300 << 8;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.expansion = true;
        World world(&*data, -1, -1);
        world.enter(std::move(character));
        auto& lead = world.lead();
        const Level* level = data->level(field);
        assert(level);
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        const auto arrive = [&] {
            const auto [spot_x, spot_y] = level->nearest_free(float(level->ds1.width()) / 2, float(level->ds1.height()) / 2);
            world.arrive(level, spot_x, spot_y, "the test");
            world.fight.monsters.clear();
        };
        for (int times = 0; times < 3; ++times) {
            arrive();
            auto beast = make_monster(*data, 0, lead.player.x + 1.f, lead.player.y, rng, 0, true, 1, level->id);
            beast.aware = true;
            world.fight.add_monster(std::move(beast), world.level);
            lead.character.stats.values[d2d::d2s::kLife] = lead.character.stats.get(d2d::d2s::kMaxLife) / 10;
            bool left = false;
            for (int tick = 0; tick < 30 && !left; ++tick) left = brain.tick(d2d::autopilot::snapshot_from(world)).action == ClientAction::save_and_restart;
            assert(left);
            brain.new_game();
        }
        lead.character.stats.values[d2d::d2s::kLife] = lead.character.stats.get(d2d::d2s::kMaxLife);
        arrive();
        static_cast<void>(brain.tick(d2d::autopilot::snapshot_from(world)));
        std::string objective(brain.status().objective);
        std::printf("after three close calls in level %d: %s\n", field, objective.c_str());
        std::fflush(stdout);
        return objective;
    };
    assert(after_setbacks(2, 76 /* the Spider Forest */, d2d::rules::LamEsenQuest::kQuest, d2d::rules::LamEsenQuest::kQuest).starts_with("Level up"));
    assert(!after_setbacks(3, areas::kRiverOfFlame, d2d::rules::HellforgeQuest::kQuest, d2d::rules::TerrorQuest::kQuest).starts_with("Level up"));
    std::puts("OK: alone in Normal's Act 4 he goes on after three close calls");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_lone_setbacks: %s\n", error.what());
    return 1;
}
