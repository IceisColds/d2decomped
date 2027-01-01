// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <character.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <independent_party.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <npc.hpp>
#include <object_ids.hpp>
#include <protocol.hpp>
#include <world.hpp>


#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>

int main() try {
    using namespace d2d::game;
    namespace ids = d2d::rules::level_ids;
    const auto* root = std::getenv("D2_MPQ_DIR");
    if (!root || !std::filesystem::exists(std::filesystem::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const auto* patch = std::getenv("D2_PATCH_INSTALLER");
    auto data = load_game_data(root, patch ? std::filesystem::path(patch) : std::filesystem::path{}, 4660);
    assert(data);
    d2d::rules::Rng random(7);
    const auto create = [&](const char* name) {
        auto fresh = new_character(*data, 1, name, false, true, random);
        Character hero;
        hero.name = name;
        hero.expansion = true;
        hero.character_class = 1;
        hero.header = std::move(fresh.header);
        hero.stats = std::move(fresh.stats);
        hero.items = std::move(fresh.items);
        hero.panel = panel_stats(*data, hero.header, hero.items, hero.stats);
        return hero;
    };
    World world(&*data, -1, -1);
    world.enter(create("One"));
    auto& member = world.join(create("Two"));
    member.offline_follower = true;
    const auto* town = world.level;
    auto& leader = world.lead();
    leader.on_level = member.on_level = town;
    d2d::autopilot::IndependentParty party;
    int published = 0;
    const auto prepare = [&] { party.prepare(world, true, false, [&] { ++published; }); };
    prepare();
    assert(!party.requested() && !party.active() && !world.split_levels && !world.turn_done);
    party.request(true);
    prepare();
    assert(party.active() && world.split_levels && !world.turn_done);
    const auto* field = data->level(ids::kBloodMoor);
    assert(field);
    world.act_as(member);
    world.go_alone(field, field->start.first, field->start.second, "test");
    world.act_as(leader);
    const auto life = leader.character.stats.get(d2d::d2s::kLife);
    const auto origin = leader.player.x;
    leader.running = false;
    party.tick(world, { Order{ leader.id, cmd::Run{ true } } }, 50040, 50000, false);
    assert(!leader.autopiloted && leader.running && member.autopiloted && !published);
    assert(world.actor == &leader && world.level == town && member.on_level == field);
    party.request(false);
    prepare();
    assert(party.active() && world.split_levels);
    member.pmode = member.last_pmode = kModeDD;
    member.character.stats.values[d2d::d2s::kLife] = 0;
    party.tick(world, {}, 50080, 50040, false);
    assert(leader.character.stats.get(d2d::d2s::kLife) == life && leader.player.x == origin && !leader.ghost);
    assert(member.on_level == town && member.character.stats.get(d2d::d2s::kLife) > 0);
    prepare();
    assert(!party.active() && !world.split_levels && !member.autopiloted && !member.on_level);
    party.request(true);
    party.prepare(world, false, true, [&] { ++published; });
    party.tick(world, {}, 50120, 50080, false);
    assert(!party.active() && world.split_levels && published == 1);
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
