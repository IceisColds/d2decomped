// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A Barbarian with War Cry plays for the party (d2d's own: the autopilot's): War Cry on what presses on him, once till
// the stun runs out, his shouts for everyone in reach who lacks one, Find Potion on corpses when someone is short.
// Without War Cry he shouts and fights as he did.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <d2s_items.hpp>
#include <fighter.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <uniques.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

namespace {

// The skill `commands` cast, -1 none.
int cast_of(const std::vector<Command>& commands) {
    for (const auto& command : commands)
        if (const auto* use = std::get_if<cmd::UseSkill>(&command)) return use->skill;
    return -1;
}

void place(World::Player& player, float spot_x, float spot_y) {
    player.player.x = player.target_x = player.player.goal_x = spot_x;
    player.player.y = player.target_y = player.player.goal_y = spot_y;
    player.player.walking = false;
    player.player.path.clear();
}

}  // namespace

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    const auto make = [&](int cls, const char* name) {
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    const auto skill = [&](std::string_view name) { return data->skills.by_name.at(std::string(name)); };
    const auto& ids = data->skills.class_ids[std::size_t(d2d::d2s::kBarbarian)];
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kSorceress, "Leader"));
    world.join(make(d2d::d2s::kBarbarian, "Shouter")).offline_follower = true;
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    std::uint32_t now = 3000 * kTickMs;
    world.act_as(world.lead());
    world.tick({}, now, now - kTickMs);
    auto& leader = world.lead();
    auto& hero = *world.players.back();
    auto& stats = hero.character.stats;
    const auto learn = [&](std::string_view name, int points) { stats.skills[std::size_t(std::ranges::find(ids, skill(name)) - ids.begin())] = std::uint8_t(points); };
    stats.values[d2d::d2s::kMana] = stats.values[d2d::d2s::kMaxMana] = 200 << 8;
    place(hero, 40.f, 40.f);
    place(leader, 41.f, 40.f);
    world.act_as(hero);
    const auto stand = [&](int count, float away, d2d::rules::Boss boss = d2d::rules::Boss::none) {
        world.fight.monsters.clear();
        for (int number = 0; number < count; ++number) {
            auto& foe = world.fight.monsters.emplace_back();
            foe.type = data->monsters.by_id.at("fallen1");
            foe.id = 1000 + number;
            foe.boss = boss;
            foe.hit_points = foe.stats.hit_points = 10000;
            foe.mode = "NU";
            foe.unit.x = 40.f + away;
            foe.unit.y = 40.f + float(number) * 0.3f;
        }
    };
    d2d::autopilot::Walker walker;
    const auto fights = [&](d2d::autopilot::Fighter& fighter) {
        std::vector<Command> commands;
        fighter.tick();
        const bool engaged = fighter.fight(world, walker, commands, 10.f);
        assert(engaged);
        return cast_of(commands);
    };
    const auto first = [&] { d2d::autopilot::Fighter fighter; return fights(fighter); };
    const auto shouts = [&](d2d::autopilot::Fighter& fighter) {
        std::vector<Command> commands;
        fighter.tick();
        const bool shouted = fighter.buff(world, commands, false);
        assert(shouted == (cast_of(commands) >= 0));
        return cast_of(commands);
    };
    const auto shout = [&] { d2d::autopilot::Fighter fighter; return shouts(fighter); };
    const int war_cry = skill("War Cry"), orders = skill("Battle Orders");

    // Today's build: no War Cry, so no cry, and Battle Orders again after its 30 seconds though everyone has it.
    learn("Concentrate", 1);
    learn("Battle Orders", 5);
    using d2d::rules::Boss;
    stand(3, 1.f);
    assert(first() == skill("Concentrate"));
    world.fight.monsters.clear();
    hero.self_states.push_back({ orders, 5, world.now + 600000 });
    leader.self_states.push_back({ orders, 5, world.now + 600000 });
    assert(shout() == orders);

    // War Cry on two or more in reach; not on what it has stunned, not from further off, not on champions alone.
    learn("War Cry", 10);
    stand(3, 1.f);
    assert(first() == war_cry);
    d2d::autopilot::Fighter fighter;
    assert(fights(fighter) == war_cry);
    assert(fights(fighter) != war_cry);
    for (auto& foe : world.fight.monsters) foe.stunned_until = world.now + 3000;
    assert(first() == skill("Concentrate"));
    for (auto& foe : world.fight.monsters) foe.stunned_until = world.now + 200;           // the next is due
    assert(first() == war_cry);
    stand(3, 3.f);
    assert(first() != war_cry);
    stand(3, 1.f, Boss::champion);
    assert(first() != war_cry);
    // One alone with mana to spare.
    stand(1, 1.f);
    assert(first() == war_cry);
    stats.values[d2d::d2s::kMana] = 80 << 8;
    assert(first() != war_cry);
    stats.values[d2d::d2s::kMana] = 2 << 8;
    stand(3, 1.f);
    assert(first() != war_cry);
    stats.values[d2d::d2s::kMana] = 200 << 8;

    // Shouts: none while everyone in reach has it for long enough, and again when someone hasn't or it runs out.
    world.fight.monsters.clear();
    assert(shout() == -1);
    leader.self_states.clear();
    assert(shout() == orders);
    d2d::autopilot::Fighter caller;
    assert(shouts(caller) == orders);
    assert(shouts(caller) == -1);                       // it's on its way
    place(leader, 48.f, 40.f);
    assert(shout() == -1);                              // it wouldn't get there
    place(leader, 41.f, 40.f);
    leader.self_states.push_back({ orders, 5, world.now + 10000 });
    assert(shout() == orders);                          // ten seconds left: before the next fight
    stand(1, 5.f);
    assert(shout() == -1);                              // in one it waits
    leader.self_states.back().until = world.now + 2000;
    assert(shout() == orders);
    leader.self_states.back().until = world.now + 600000;

    // Find Potion on a corpse close by, with no monster about, while someone's short.
    const int find_potion = skill("Find Potion");
    learn("Find Potion", 1);
    stand(1, 1.f);
    auto& corpse = world.fight.monsters.front();
    corpse.hit_points = 0;
    corpse.mode = "DD";
    const auto searches = [&](int with) {
        d2d::autopilot::Fighter searcher;
        std::vector<Command> commands;
        searcher.tick();
        static_cast<void>(searcher.forage(world, walker, commands));
        return cast_of(commands) == with;
    };
    const auto forages = [&] { return searches(find_potion); };
    const auto stock = [&](World::Player& member) {
        std::erase_if(member.character.items, [](const auto& item) { return item.location == d2d::d2s::item_location::kStored; });
        for (int number = 0; number < 40; ++number) {
            auto& bottle = member.character.items.emplace_back();
            bottle.id = 7000 + 100 * member.id + number;
            bottle.code = number % 2 ? "hp5" : "mp5";
            bottle.location = d2d::d2s::item_location::kStored;
            bottle.panel = d2d::d2s::item_panel::kInventory;
        }
    };
    assert(forages());
    corpse.corpse_used = true;
    assert(!forages());
    corpse.corpse_used = false;
    stock(leader);
    assert(!forages());                                 // a new hero's four are enough for a belt of four
    hero.character.items.clear();
    assert(forages());
    stock(hero);
    assert(!forages());
    leader.character.items.clear();
    assert(forages());
    learn("War Cry", 0);
    assert(!forages());
    learn("War Cry", 10);

    // Nobody short: Find Item, on what a champion or a unique left first, and while a summoner is short of skeletons on
    // nothing else.
    const int find_item = skill("Find Item");
    stock(leader);
    stock(hero);
    assert(!searches(find_item));
    learn("Find Item", 1);
    assert(searches(find_item));
    auto champion = corpse;
    champion.id = 2001;
    champion.unit.x = corpse.unit.x + 2.5f;
    champion.boss = d2d::rules::Boss::champion;
    world.fight.monsters.push_back(champion);
    assert(!searches(find_item));                       // he walks to it, past the plain one at his feet
    world.fight.monsters.pop_back();
    auto& summoner = world.join(make(d2d::d2s::kNecromancer, "Summoner"));
    const auto& his = data->skills.class_ids[std::size_t(d2d::d2s::kNecromancer)];
    summoner.character.stats.skills[std::size_t(std::ranges::find(his, skill("Raise Skeleton")) - his.begin())] = 5;
    world.act_as(hero);
    assert(!searches(find_item));
    world.fight.monsters.front().boss = d2d::rules::Boss::champion;
    assert(searches(find_item));
    auto alive = corpse;
    alive.id = 2000;
    alive.hit_points = 100;
    alive.mode = "NU";
    alive.unit.x = 44.f;
    world.fight.monsters.push_back(alive);
    assert(!forages());
    std::puts("OK: a Barbarian with War Cry plays for the party");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_support: %s\n", error.what());
    return 1;
}
