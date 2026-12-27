// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A hero alone in Nightmare, with the High Council beaten once, goes past what's in Travincal on the way to Mephisto (d2d's
// own: game.exe has no autopilot). Not what stands right by them, nor before that, in Normal or with a party.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <ds1.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <quests_act3.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iterator>
#include <utility>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    namespace quest = d2d::rules::quest;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    constexpr int temple = d2d::rules::BlackenedTempleQuest::kQuest, guardian = d2d::rules::GuardianQuest::kQuest;
    const auto make = [&](const char* name, int difficulty, bool beaten) {
        auto fresh = new_character(*data, d2d::d2s::kBarbarian, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = d2d::d2s::kBarbarian;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        std::ranges::copy_if(fresh.items, std::back_inserter(character.items), [](const auto& item) { return item.location == d2d::d2s::item_location::kEquipped; });
        character.header.difficulty = {};
        character.header.difficulty[std::size_t(difficulty)] = 0x80 | 2;                      // in Act 3
        for (int done = 1; done < guardian; ++done)
            if (beaten || (done != temple && done != d2d::rules::KhalimQuest::kQuest)) quest::set(character.header.quests[std::size_t(difficulty)], done, 0);
        auto& stats = character.stats.values;
        stats[d2d::d2s::kLevel] = 52;
        stats[d2d::d2s::kGold] = 200000;
        stats[d2d::d2s::kMaxLife] = stats[d2d::d2s::kLife] = 900 << 8;
        stats[d2d::d2s::kMaxMana] = stats[d2d::d2s::kMana] = 200 << 8;
        for (int box = 0; box < 4; ++box) {             // no trip home for potions
            auto& potion = character.items.emplace_back();
            potion.code = box % 2 ? "mp5" : "hp5";
            potion.id = 9000 + box;
            potion.location = d2d::d2s::item_location::kBelt;
            potion.column = box;
        }
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.expansion = true;
        return character;
    };
    // Whether a monster `off` cells away is fought.
    const auto fights = [&](int difficulty, bool beaten, bool alone, float off) {
        set_map_seed(*data, seed, difficulty);
        World world(&*data, -1, -1);
        world.enter(make("Rurik", difficulty, beaten));
        if (!alone) world.join(make("Guard", difficulty, beaten)).offline_follower = true;
        auto& lead = world.lead();
        world.act_as(lead);
        const Level* level = data->level(d2d::rules::level_ids::kTravincal);
        assert(level);
        const auto [spot_x, spot_y] = level->nearest_free(float(level->ds1.width()) / 2, float(level->ds1.height()) - 12);
        world.arrive(level, spot_x, spot_y, "the test");
        for (const auto& member : world.players) { member->player.x = lead.player.x; member->player.y = lead.player.y; }
        world.fight.monsters.clear();
        auto beast = make_monster(*data, 0, lead.player.x + off, lead.player.y, rng, 0, true, difficulty, level->id);
        beast.aware = true;
        world.fight.add_monster(std::move(beast), world.level);
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        bool fought = false;
        for (int tick = 0; tick < 5 && !fought; ++tick) {
            static_cast<void>(brain.tick(d2d::autopilot::snapshot_from(world)));
            fought = brain.status().phase == d2d::autopilot::Phase::combat;
        }
        std::printf("difficulty %d, beaten %d, alone %d, %.0f cells: %s, fought %d\n", difficulty, int(beaten), int(alone), double(off), brain.status().objective.c_str(), int(fought));
        std::fflush(stdout);
        return fought;
    };
    assert(!fights(1, true, true, 5.f));
    assert(fights(1, true, true, 1.f));
    assert(fights(1, false, true, 5.f));
    assert(fights(1, true, false, 5.f));
    assert(fights(0, true, true, 5.f));
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_past_council: %s\n", error.what());
    return 1;
}
