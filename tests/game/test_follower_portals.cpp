// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party's town portals (d2d's own): the leader of eight finds the way back by the last follower's, may take
// it to a level whose quest isn't done, and may click it. And the leader waits in Tristram till Cain has gone home.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <errands.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <quests.hpp>
#include <route.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>

namespace fs = std::filesystem;
using namespace d2d::game;
namespace ids = d2d::rules::level_ids;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int kMap = 7, kHeroes = 8;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, kMap);
    assert(data);
    set_map_seed(*data, kMap, 0);
    d2d::rules::Rng rng(kMap);
    const auto hero = [&](const std::string& name) {
        auto fresh = new_character(*data, d2d::d2s::kAmazon, name.c_str(), false, true, rng);
        Character character;
        character.name = name;
        character.character_class = d2d::d2s::kAmazon;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        character.stats.values[d2d::d2s::kLevel] = 9;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    World world(&*data, -1, -1);
    world.enter(hero("Leader"));
    for (int index = 1; index < kHeroes; ++index) world.join(hero("Hero" + std::to_string(index)));
    assert(world.players.size() == std::size_t(kHeroes));
    for (std::size_t index = 1; index < world.players.size(); ++index) world.players[index]->offline_follower = true;
    world.act_as(world.lead());

    // Home by the last one's portal: its other end is the last slot of all.
    const auto* wood = data->level(ids::kDarkWood);
    assert(wood && world.level->id == ids::kRogueEncampment);
    const std::size_t pair = world.players.back()->portal_pair;
    assert(pair + 2 == world.portal.size() && World::portal_clicks(int(pair) + 1));
    assert(!World::portal_clicks(int(World::kGamePortals)));               // Cain's, which takes no click
    world.portal[pair] = { wood, 20.f, 20.f, 0 };
    world.portal[pair + 1] = { world.level, float(world.lead().player.x) + 1.f, float(world.lead().player.y), 0 };
    d2d::autopilot::LevelGraph graph;
    graph.refresh(*data);
    const auto hop = d2d::autopilot::next_hop_to(world, graph, ids::kDarkWood, false);
    std::printf("back to the wood: hop %d by portal %d of %d\n", int(hop.kind), hop.index, int(world.portal.size()));
    std::fflush(stdout);
    assert(hop.kind == d2d::autopilot::Hop::Kind::portal && hop.index == int(pair) + 1);

    // A level that asks a stranger for its quest lets the leader in by a follower's.
    if (data->level_quest.size() <= std::size_t(ids::kDarkWood)) data->level_quest.resize(std::size_t(ids::kDarkWood) + 1);
    data->level_quest[std::size_t(ids::kDarkWood)] = { d2d::rules::CainQuest::kQuest, d2d::rules::CainQuest::kQuest };
    assert(world.portal_lets_in(pair + 1, 1000));

    // Freed, Cain walks to his own portal: the leader sees him off, then goes to Akara.
    const auto* tristram = data->level(ids::kTristram);
    assert(tristram);
    const auto [spot_x, spot_y] = tristram->nearest_free(float(tristram->ds1.width()) / 2, float(tristram->ds1.height()) / 2);
    world.arrive(tristram, spot_x, spot_y, "the test");
    auto& quests = world.lead().character.header.quests[0];
    d2d::rules::quest::set(quests, d2d::rules::DenQuest::kQuest, 0);
    d2d::rules::quest::set(quests, d2d::rules::BurialQuest::kQuest, 0);
    d2d::rules::quest::set(quests, d2d::rules::CainQuest::kQuest, 1);
    const auto never = [](const d2d::autopilot::Errand&) { return false; };
    // The last stone took the scroll and the way isn't open yet: they wait there, and don't set off for the tree.
    d2d::rules::quest::set(quests, d2d::rules::CainQuest::kQuest, 1, false);
    d2d::rules::quest::set(quests, d2d::rules::CainQuest::kQuest, 3);
    world.cain.stones_done = true;
    const auto held_up = d2d::autopilot::next_errand(world, never);
    assert(held_up.kind == d2d::autopilot::Errand::Kind::wait && held_up.level == ids::kStonyField);
    d2d::rules::quest::set(quests, d2d::rules::CainQuest::kQuest, 1);
    world.cain_walk.npc = 0;
    assert(d2d::autopilot::next_errand(world, never).kind == d2d::autopilot::Errand::Kind::wait);
    world.cain_walk.npc = -1;
    assert(d2d::autopilot::next_errand(world, never).kind == d2d::autopilot::Errand::Kind::talk);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_follower_portals: %s\n", error.what());
    return 1;
}
