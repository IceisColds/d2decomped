// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include "stash_fixture.hpp"

#include <character.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <independent_party.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <npc.hpp>
#include <object_ids.hpp>
#include <protocol.hpp>
#include <world.hpp>
#include <world/split_save.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <stdexcept>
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
    const auto worn = std::ranges::count(member.character.items, d2d::d2s::item_location::kEquipped, &d2d::d2s::Item::location);
    assert(worn > 0);
    world.swap_to(field);
    world.act_as(member);
    member.character.stats.values[d2d::d2s::kLife] = 0;
    world.fight.set_pmode(kModeDT, 50000);
    world.act_as(leader);
    world.swap_to(town);
    for (std::uint32_t now = 50000; now < 54000 && member.on_level != town; now += kTickMs) {
        prepare();
        party.tick(world, {}, now + kTickMs, now, false);
        assert(!leader.autopiloted && !leader.ghost && leader.on_level == town && world.actor == &leader);
    }
    assert(member.on_level == town && member.character.header.died());
    assert(member.character.stats.get(d2d::d2s::kLife) > 0 && leader.character.stats.get(d2d::d2s::kLife) == life);
    assert(member.corpses.size() == 1 && member.corpses.front().level == field);
    assert(std::ptrdiff_t(member.corpses.front().items.size()) == worn && leader.corpses.empty());
    assert(!member.ghost && !published);

    // Only the Countess traveller gets a single safe recovery in town.
    // An occupied hand defers it. Save both outcomes and re-enter the game.
    const auto trip_death = [&](bool defer) {
        d2d::test::StashFolder folder("test_trip_death");
        const CharacterStore store{ .dir = folder.dir, .tables = &*data->item_tables };
        World game(&*data, -1, -1);
        game.characters = &store;
        game.enter(create("Alex"));
        auto& runner = game.join(create("Ember"));
        runner.offline_follower = true;
        auto& items = runner.character.items;
        namespace save = d2d::d2s;
        const auto equipped = std::ranges::find(items, save::item_location::kEquipped, &save::Item::location);
        assert(equipped != items.end());
        const auto weapon = equipped->code;
        const auto serial = equipped->uid;
        d2d::autopilot::IndependentParty split;
        assert(split.start_countess(game, runner.id));
        split.prepare(game, true, false, {});
        game.act_as(runner);
        game.go_alone(field, field->start.first, field->start.second, "test");
        game.swap_to(field);
        runner.character.stats.values[save::kLife] = 0;
        game.fight.set_pmode(kModeDT, 50000);
        game.act_as(game.lead());
        game.swap_to(town);
        for (std::uint32_t now = 50000; now < 56000 && !split.trip().finished(); now += kTickMs) {
            split.tick(game, {}, now + kTickMs, now, false);
            if (defer && runner.on_level == town && !runner.held && !items.empty()) {
                runner.held = std::move(items.back());
                items.pop_back();
            }
        }
        assert(split.trip().finished() && split.trip().deaths == 1 && runner.on_level == town);
        if (runner.held) {
            items.push_back(std::move(*runner.held));
            runner.held.reset();
        }
        const auto matches = [&](const auto& item) { return item.uid == serial && item.code == weapon; };
        assert(std::ranges::count_if(items, matches) == int(!defer));
        assert(runner.corpses.size() == std::size_t(defer));
        const auto saved = save_split_party(game);
        if (!saved.empty()) throw std::runtime_error(saved);
        auto loaded = store.load("Ember", *data);
        if (!loaded) throw std::runtime_error(loaded.error());
        World next(&*data, -1, -1);
        next.enter(std::move(*loaded));
        auto& revived = next.lead();
        assert(in_town(next.level) && revived.corpses.size() == std::size_t(defer));
        if (defer) {
            assert(revived.corpses.front().level == next.level);
            assert(std::ranges::count_if(revived.corpses.front().items, matches) == 1);
            next.take_corpse_items(0, 60000);
        }
        assert(revived.corpses.empty() && std::ranges::count_if(revived.character.items, matches) == 1);
    };
    trip_death(false);
    trip_death(true);

    // A runner that used the last scroll cannot keep a whole game split.
    World stranded(&*data, -1, -1);
    stranded.enter(create("Alex"));
    auto& walker = stranded.join(create("Ember"));
    walker.offline_follower = true;
    d2d::autopilot::IndependentParty recall;
    assert(recall.start_countess(stranded, walker.id));
    recall.prepare(stranded, true, false, {});
    std::erase_if(walker.character.items, [](const auto& item) { return item.code == "tsc" || item.code == "tbk"; });
    stranded.act_as(walker);
    stranded.go_alone(field, field->start.first, field->start.second, "test");
    stranded.act_as(stranded.lead());
    recall.request(false);
    for (std::uint32_t now = 60000; now < 100000 && !recall.trip().finished(); now += kTickMs)
        recall.tick(stranded, {}, now + kTickMs, now, false);
    assert(recall.trip().finished() && recall.trip().deaths == 0 && walker.on_level == town);
    recall.prepare(stranded, true, false, {});
    assert(!recall.active() && !stranded.lead().autopiloted);
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
