// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A hero alone at Duriel (d2d's own: game.exe has no autopilot). His lair has no dead to raise, so a Necromancer whose
// skeletons are gone leaves for new ones, unless Duriel's all but dead, and comes back once he has them all. With
// Duriel dead he waits for Tyrael's door, which takes a second to open, and hears him in the same game. Diablo's the
// same, once he's out and all else in the Chaos Sanctuary is dead; so's Baal's throne once no corpse is left.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <errands.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <monster_ids.hpp>
#include <protocol.hpp>
#include <quests.hpp>
#include <route.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    namespace ids = d2d::rules::level_ids;
    using Tombs = d2d::rules::SevenTombsQuest;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kNecromancer, "Nox", false, true, rng);
    Character character;
    character.name = "Nox";
    character.character_class = d2d::d2s::kNecromancer;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    character.stats.values[d2d::d2s::kLevel] = 20;
    character.stats.values[d2d::d2s::kGold] = 20000;
    for (int potion = 0; potion < 8; ++potion) {                    // neither poor nor thirsty: no other errand first
        auto& drink = character.items.emplace_back();
        drink.id = 9000 + potion;
        drink.code = potion < 6 ? "hp3" : "tsc";
        drink.location = d2d::d2s::item_location::kStored;
        drink.panel = d2d::d2s::item_panel::kInventory;
        drink.column = 8 + potion / 4;
        drink.row = potion % 4;
    }
    for (int quest = 0; quest < Tombs::kQuest; ++quest) d2d::rules::quest::set(character.header.quests[0], quest, 0);
    d2d::rules::quest::set(character.header.quests[0], Tombs::kQuest, 2);
    d2d::rules::quest::set(character.header.quests[0], Tombs::kQuest, 5);
    const int raise = data->skills.by_name.at("Raise Skeleton");
    const auto& own = data->skills.class_ids[d2d::d2s::kNecromancer];
    character.stats.skills[std::size_t(std::ranges::find(own, raise) - own.begin())] = 10;
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = true;
    character.expansion = true;
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    world.set_waypoint(waypoint_index(*data, ids::kLutGholein));
    world.set_waypoint(waypoint_index(*data, ids::kCanyonOfTheMagi));
    auto& nox = world.lead();
    const auto supplies = nox.character.items;
    const Level* lair = data->level(Tombs::kLair);
    assert(lair && world.tombs.true_tomb > 0);
    world.portal[6] = { data->level(world.tombs.true_tomb), 20.f, 20.f, 0 };       // the way down, open since he went in

    d2d::autopilot::Brain brain;
    std::string objective;
    bool began_again = false;
    std::uint32_t now = 1000;
    const auto run = [&](int most, const auto& until) {
        for (int tick = 0; tick < most && !until(); ++tick, now += kTickMs) {
            auto& values = nox.character.stats.values;
            values[d2d::d2s::kLife] = nox.character.stats.get(d2d::d2s::kMaxLife);
            auto decision = brain.tick_party(world);
            objective = decision.status.objective;
            began_again = began_again || decision.action != d2d::autopilot::ClientAction::none;
            std::vector<Order> orders;
            for (auto& command : decision.commands) orders.push_back({ nox.id, std::move(command) });
            world.tick(orders, now + kTickMs, now);
        }
        return until();
    };
    // Into the lair, `share` percent of Duriel's life left and `army` skeletons about: whether he makes for town.
    const auto leaves = [&](int share, int army) {
        brain = {};
        brain.set_enabled(true);
        world.portal[0] = world.portal[1] = {};
        world.arrive(lair, 27.7f, 38.7f, "the test");
        world.fight.monsters.clear();
        nox.pets.clear();
        auto duriel = make_monster(*data, d2d::rules::monster_ids::kDuriel, 27.f, 41.f, rng, 0);
        duriel.hit_points = duriel.stats.hit_points * share / 100;
        world.fight.add_monster(std::move(duriel), lair);
        const auto& row = *data->skills.get(raise);
        for (int number = 0; number < army; ++number)
            world.fight.summon_one(row, data->monsters.row(row.summon), 20, world.fight.calc_env(), 23.f, 40.f + 0.3f * float(number), now);
        assert(std::ssize(nox.pets) == army);
        return run(5, [&] { return objective == "Back to town"; });
    };
    assert(!leaves(100, 5) && objective == "Duriel");
    assert(!leaves(100, 1));
    assert(!leaves(5, 0));
    assert(leaves(100, 0));
    std::puts("OK: his skeletons gone, he leaves Duriel");
    assert(run(6000, [&] { return world.level->id == ids::kCanyonOfTheMagi && objective == "New skeletons"; }) && !began_again);
    std::puts("OK: he goes for new ones where there are monsters");
    const auto& row = *data->skills.get(raise);
    const auto more = [&](int count) {
        for (int number = 0; number < count; ++number)
            world.fight.summon_one(row, data->monsters.row(row.summon), 20, world.fight.calc_env(), float(nox.player.x), float(nox.player.y), now);
        now += kTickMs;
        objective.clear();
        return run(3, [&] { return objective == "Duriel"; });
    };
    nox.pets.clear();
    assert(!more(4) && more(1));
    std::puts("OK: with all he may have he goes back");

    // As near Tyrael as it goes with the door shut: a way found from here ends here.
    const auto tyrael = d2d::autopilot::placed_monster(*data, *lair, Tombs::kTyrael);
    assert(tyrael);
    float spot_x = 27.7f, spot_y = 38.7f;                          // where the way down comes out
    for (int visit = 0; visit < 2; ++visit) {
        world.arrive(lair, spot_x, spot_y, "the test");
        world.fight.monsters.clear();
        for (int tick = 0; tick < 25; ++tick, now += kTickMs) world.tick({}, now + kTickMs, now);
        d2d::autopilot::PathFinder finder;
        const auto way = finder.to_spot(*lair, spot_x, spot_y, tyrael->first, tyrael->second, 2.f);
        std::printf("the way from %.1f %.1f: reached %d, %d spots\n", double(spot_x), double(spot_y), int(way.reached), int(way.points.size()));
        std::fflush(stdout);
        assert(!way.reached);
        if (!way.points.empty()) { spot_x = way.points.back().first; spot_y = way.points.back().second; }
    }
    world.fight.monsters.clear();
    world.act2_kill({ Tombs::kDuriel, 22, 41, lair->id }, now);
    brain = {};
    brain.set_enabled(true);
    const auto heard = [&] { return d2d::rules::quest::bit(nox.character.header.quests[0], Tombs::kQuest, 3); };
    assert(!heard());
    const bool met = run(3000, [&] { return heard() || began_again; }) && !began_again;
    std::printf("Tyrael heard %d, a new game %d, %s\n", int(heard()), int(began_again), objective.c_str());
    std::fflush(stdout);
    assert(met);
    std::puts("OK: he waits for Tyrael's door");

    // Diablo out, no skeletons left: the same way home.
    using Terror = d2d::rules::TerrorQuest;
    for (int quest = 0; quest < Terror::kQuest; ++quest) d2d::rules::quest::set(nox.character.header.quests[0], quest, 0);
    d2d::rules::quest::set(nox.character.header.quests[0], d2d::rules::HellforgeQuest::kQuest, 0);
    nox.character.stats.values[d2d::d2s::kLevel] = 30;               // no levels to gain first
    const Level* sanctuary = data->level(ids::kChaosSanctuary);
    assert(sanctuary);
    const auto star = d2d::autopilot::placed_object(*sanctuary, Terror::kStartPoint);
    assert(star);
    const auto leaves_diablo = [&](int army) {
        brain = {};
        brain.set_enabled(true);
        world.portal[0] = world.portal[1] = {};
        world.arrive(sanctuary, star->first, star->second + 8.f, "the test");
        world.terror.seals.fill(true);
        world.terror.bosses_dead = 3;
        world.terror.released = world.terror.diablo_made = true;
        world.fight.monsters.clear();
        nox.pets.clear();
        world.fight.add_monster(make_monster(*data, Terror::kDiablo, star->first, star->second, rng, 0), sanctuary);
        for (int skeleton = 0; skeleton < army; ++skeleton)
            world.fight.summon_one(row, data->monsters.row(row.summon), 20, world.fight.calc_env(), star->first + 0.3f * float(skeleton), star->second + 7.f, now);
        assert(std::ssize(nox.pets) == army);
        return run(5, [&] { return objective == "Back to town"; });
    };
    assert(!leaves_diablo(5) && objective == "Diablo");
    assert(leaves_diablo(0));
    std::puts("OK: his skeletons gone, he leaves Diablo too");
    // The seals still shut: with a corpse to raise from he stays, with none he goes for new ones there too.
    const auto leaves_seals = [&](int army, bool corpse) {
        brain = {};
        brain.set_enabled(true);
        world.portal[0] = world.portal[1] = {};
        world.arrive(sanctuary, star->first, star->second + 8.f, "the test");
        world.terror.seals.fill(false);
        world.terror.bosses_dead = 0;
        world.terror.released = world.terror.diablo_made = false;
        world.fight.monsters.clear();
        nox.pets.clear();
        world.fight.add_monster(make_monster(*data, d2d::rules::monster_ids::kDuriel, star->first, star->second, rng, 0), sanctuary);
        if (corpse) {
            auto dead = make_monster(*data, 0, star->first, star->second + 5.f, rng, 0);
            dead.hit_points = 0;
            dead.mode = "DD";
            world.fight.add_monster(std::move(dead), sanctuary);
        }
        for (int skeleton = 0; skeleton < army; ++skeleton)
            world.fight.summon_one(row, data->monsters.row(row.summon), 20, world.fight.calc_env(), star->first + 0.3f * float(skeleton), star->second + 7.f, now);
        objective.clear();
        const bool left = run(5, [&] { return objective == "Back to town"; });
        std::printf("the seals, %d of %d skeletons, corpse %d: %s\n", int(nox.pets.size()), army, int(corpse), objective.c_str());
        std::fflush(stdout);
        return left;
    };
    assert(!leaves_seals(5, false) && !leaves_seals(0, true));
    assert(leaves_seals(0, false));
    std::puts("OK: nor does he open the seals without skeletons");
    assert(leaves_diablo(0));

    // Walls round him, as of a bone prison, and the portal he came by outside them.
    const auto portal_on = [&](const Level* level) { return std::ranges::find(world.portal.begin(), world.portal.begin() + 2, level, &World::Portal::level); };
    const bool cast = run(100, [&] { return portal_on(sanctuary) != world.portal.begin() + 2; });
    assert(cast);
    auto& shut = const_cast<Level&>(*sanctuary);                     // the data's own is no constant
    const int columns = shut.ds1.width() * 5;
    for (std::size_t cell = 0; cell < shut.walk.size(); ++cell) {
        const double off = std::hypot(double(int(cell) % columns) / 5. - nox.player.x, double(int(cell) / columns) / 5. - nox.player.y);
        if (off > 3. && off < 4.) shut.walk[cell] = 0xffff;
    }
    portal_on(sanctuary)->y -= 9.f;
    const bool out = run(1000, [&] {
        world.fight.monsters.clear();
        world.fight.missiles.clear();                                // Diablo's fire
        return world.level->id == ids::kPandemoniumFortress; });
    std::printf("home from the prison %d, %s\n", int(out), objective.c_str());
    std::fflush(stdout);
    assert(out && !began_again && brain.status().deaths == 0);
    std::puts("OK: a new portal where he stands");

    // Baal's throne: with a corpse left to raise from he stays, with neither skeleton nor corpse he goes for new ones.
    using Rite = d2d::rules::RiteQuest;
    using Eve = d2d::rules::EveQuest;
    assert(d2d::autopilot::keep_shut(world, ids::kWorldstoneKeepLevel1) && d2d::autopilot::keep_shut(world, ids::kWorldstoneKeepLevel3));
    assert(!d2d::autopilot::keep_shut(world, ids::kFrozenTundra));
    for (int quest = 0; quest <= Rite::kQuest; ++quest) d2d::rules::quest::set(nox.character.header.quests[0], quest, 0);
    assert(!d2d::autopilot::keep_shut(world, ids::kWorldstoneKeepLevel1));
    std::puts("OK: the Keep opens with the Ancients beaten");
    nox.character.stats.values[d2d::d2s::kLevel] = 33;
    nox.character.stats.values[d2d::d2s::kGold] = 100000;
    const Level* throne = data->level(ids::kThroneOfDestruction);
    assert(throne);
    const auto seat = d2d::autopilot::placed_monster(*data, *throne, Eve::kBaalThrone);
    assert(seat);
    const auto leaves_throne = [&](int army, bool corpse, float corpse_off = 7.f) {
        brain = {};
        brain.set_enabled(true);
        world.portal[0] = world.portal[1] = {};
        world.arrive(throne, seat->first, seat->second + 8.f, "the test");
        world.fight.monsters.clear();
        nox.pets.clear();
        nox.character.items = supplies;
        world.fight.add_monster(make_monster(*data, d2d::rules::monster_ids::kDuriel, seat->first, seat->second + 3.f, rng, 0), throne);
        if (corpse) {
            auto dead = make_monster(*data, 0, seat->first, seat->second + 8.f - corpse_off, rng, 0);
            dead.hit_points = 0;
            dead.mode = "DD";
            world.fight.add_monster(std::move(dead), throne);
        }
        for (int skeleton = 0; skeleton < army; ++skeleton)
            world.fight.summon_one(row, data->monsters.row(row.summon), 20, world.fight.calc_env(), seat->first + 0.3f * float(skeleton), seat->second + 7.f, now);
        assert(std::ssize(nox.pets) == army);
        objective.clear();
        const bool left = run(5, [&] { return objective == "Back to town"; });
        std::printf("throne, %d skeletons, corpse %d: %s\n", army, int(corpse), objective.c_str());
        std::fflush(stdout);
        return left;
    };
    assert(!leaves_throne(5, false) && objective == "The Throne of Destruction");
    assert(!leaves_throne(0, true));
    assert(leaves_throne(0, false) && leaves_throne(0, true, 12.f));
    std::puts("OK: his skeletons gone and no dead to raise, he leaves the throne");
    world.set_waypoint(waypoint_index(*data, ids::kWorldstoneKeepLevel2));
    assert(leaves_throne(0, false));
    assert(run(3000, [&] { return world.level != throne; }));
    const bool above = run(6000, [&] { return world.level == throne || (world.level->id >= ids::kWorldstoneKeepLevel1 && world.level->id <= ids::kWorldstoneKeepLevel3); });
    std::printf("for new skeletons to level %d, %s\n", world.level->id, objective.c_str());
    std::fflush(stdout);
    assert(above && world.level != throne && objective == "New skeletons");
    std::puts("OK: not back to the throne by his own portal");

    // Baal himself: no dead lie in his chamber.
    const Level* chamber = data->level(Eve::kChamber);
    assert(chamber);
    const auto leaves_baal = [&](int army) {
        brain = {};
        brain.set_enabled(true);
        world.portal[0] = world.portal[1] = {};
        const auto stand = d2d::autopilot::placed_monster(*data, *chamber, Eve::kBaal).value_or(chamber->start);
        world.arrive(chamber, stand.first, stand.second + 6.f, "the test");
        world.fight.monsters.clear();
        nox.pets.clear();
        nox.character.items = supplies;
        world.fight.add_monster(make_monster(*data, Eve::kBaal, stand.first, stand.second, rng, 0), chamber);
        for (int skeleton = 0; skeleton < army; ++skeleton)
            world.fight.summon_one(row, data->monsters.row(row.summon), 20, world.fight.calc_env(), stand.first + 0.3f * float(skeleton), stand.second + 5.f, now);
        assert(std::ssize(nox.pets) == army);
        objective.clear();
        const bool left = run(5, [&] { return objective == "Back to town"; });
        std::printf("Baal, %d skeletons: %s\n", army, objective.c_str());
        std::fflush(stdout);
        return left;
    };
    assert(!leaves_baal(5) && objective == "Baal");
    assert(leaves_baal(0));
    std::puts("OK: his skeletons gone, he leaves Baal");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_duriel: %s\n", error.what());
    return 1;
}
