// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// An Amazon with Lightning Fury throws it into big packs, not at a few, and keeps her last javelins to strike with. She
// takes javelins over a better spear, buys and keeps a second stack, has both filled up again, and swaps to the
// spare when she's down to the last few. Before it she takes a spear, or quick javelins, and strikes with what does
// the target most. One who misses the monster beside her for a while doesn't give up on it.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <monster_ids.hpp>
#include <protocol.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;
namespace place = d2d::d2s::item_location;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    set_map_seed(*data, seed, 0);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kAmazon, "Leader", false, true, rng);
    Character made;
    made.name = "Leader";
    made.character_class = d2d::d2s::kAmazon;
    made.header = std::move(fresh.header);
    made.stats = fresh.stats;
    for (const int stat : { d2d::d2s::kLife, d2d::d2s::kMaxLife, d2d::d2s::kMana, d2d::d2s::kMaxMana }) made.stats.values[stat] = 500 << 8;
    made.stats.values[d2d::d2s::kLevel] = 60;
    made.stats.values[d2d::d2s::kStr] = made.stats.values[d2d::d2s::kDex] = 150;
    made.stats.values[d2d::d2s::kGold] = 50000;
    made.fresh = true;
    made.expansion = true;
    made.panel = panel_stats(*data, made.header, made.items, made.stats);
    World world(&*data, -1, -1);
    world.enter(std::move(made));
    world.act_as(world.lead());
    auto& hero = world.lead();
    const auto learn = [&](const char* name) {
        const auto& ids = data->skills.class_ids[std::size_t(d2d::d2s::kAmazon)];
        hero.character.stats.skills[std::size_t(std::ranges::find(ids, data->skills.by_name.at(name)) - ids.begin())] = 10;
    };
    const auto thing = [&](int id, const char* code, int quantity) {
        d2d::d2s::Item item;
        item.id = id;
        item.code = code;
        item.quality = 2;
        item.identified = true;
        item.quantity = quantity;
        item.durability = item.max_durability = 30;
        item.location = place::kStored;
        item.panel = d2d::d2s::item_panel::kInventory;
        return item;
    };
    const auto hold = [&](d2d::d2s::Item item) {
        item.location = place::kEquipped;
        item.slot = d2d::d2s::body_location::kRightArm;
        return item;
    };

    // What she fights with.
    auto& items = hero.character.items;
    items = { hold(thing(1, "9ja", 60)) };
    const auto pike = thing(2, "7p7", -1), harpoon = thing(3, "9ts", 80);
    const bool spear_first = d2d::autopilot::gear_score(world, pike) > d2d::autopilot::gear_score(world, items.front());
    // With Power Strike, a quick weapon before a strong one; a spear before plain javelins, but not before quick ones.
    const int jabbing = d2d::autopilot::potions_needed(world, false);
    learn("Power Strike");
    // Her strikes take mana: more potions for it, once she has the gold.
    const int striking = d2d::autopilot::potions_needed(world, false);
    hero.character.stats.values[d2d::d2s::kGold] = 500;
    assert(striking >= jabbing + 9 && d2d::autopilot::potions_needed(world, false) == jabbing);
    hero.character.stats.values[d2d::d2s::kGold] = 50000;
    const auto trident = thing(4, "tri", -1), plain = thing(5, "jav", 60);
    auto quick = trident, strong = trident, quick_javelins = plain;
    quick.quality = strong.quality = quick_javelins.quality = 4;
    quick.props = quick_javelins.props = { { .stat = d2d::d2s::kFasterAttackRate, .value = 20 } };
    strong.props = { { .stat = d2d::d2s::kMaxDamagePercent, .value = 60 } };
    const auto worth = [&](const d2d::d2s::Item& item) { return d2d::autopilot::gear_score(world, item); };
    std::printf("Power Strike: Trident %.0f, 20%% faster %.0f, 60%% stronger %.0f, javelins %.0f, 20%% faster %.0f\n", double(worth(trident)), double(worth(quick)),
                double(worth(strong)), double(worth(plain)), double(worth(quick_javelins)));
    assert(worth(quick) > worth(strong) && worth(trident) > worth(plain) && worth(quick_javelins) > worth(trident) && !d2d::autopilot::throws_javelins(world, hero));
    learn("Charged Strike");
    learn("Lightning Fury");
    const bool throws = d2d::autopilot::throws_javelins(world, hero), javelins_now = d2d::autopilot::gear_score(world, pike) < d2d::autopilot::gear_score(world, items.front());
    assert(spear_first && throws && javelins_now);

    // The spare: bought, kept, and no third.
    d2d::rules::Store store;
    store.npc = 0;
    store.npc_id = "charsi";
    store.header = hero.character.header;
    store.tabs[0] = { pike, harpoon };
    const int wanted = d2d::autopilot::javelin_purchase(world, store, 50000), poor = d2d::autopilot::javelin_purchase(world, store, 10);
    assert(wanted == 3 && poor == -1);
    // Potions strewn over every column: moved together till a stack goes in, no more than need be.
    const auto alone = items;
    for (int column = 0; column < 10; ++column) {
        items.push_back(thing(100 + column, "hp5", -1));
        items.back().column = column;
        items.back().row = column % 4;
    }
    const bool strewn = d2d::autopilot::javelin_purchase(world, store, 50000) < 0;
    // The leader's shop waits for that.
    hero.store = store;
    hero.offline_follower = true;
    const bool waits = d2d::autopilot::follower_buying(world, 1.f);
    hero.offline_follower = false;
    hero.store = {};
    int moves = 0;
    std::uint32_t clock = 0;
    for (auto tidy = d2d::autopilot::room_for_javelins(world, store); !tidy.empty() && moves < 20; tidy = d2d::autopilot::room_for_javelins(world, store), ++moves) {
        std::vector<Order> orders;
        for (const auto& command : tidy) orders.push_back({ hero.id, command });
        clock += kTickMs;
        world.tick(orders, clock, clock - kTickMs);
    }
    const bool room = d2d::autopilot::javelin_purchase(world, store, 50000) == 3 && !hero.held;
    assert(strewn && waits && moves == 1 && room && items.size() == alone.size() + 10);
    items = alone;
    items.push_back(thing(4, "9ja", 60));
    items.back().column = 2;
    const bool another = d2d::autopilot::javelin_purchase(world, store, 50000) >= 0;
    const auto kept = d2d::autopilot::fate_of(world, items.back());
    assert(!another && kept == d2d::autopilot::ItemFate::keep);

    // Down to the last few: the other stack in hand. With both down it's worth a trip.
    items.front().quantity = d2d::autopilot::kJavelinsKept;
    const bool swaps = d2d::autopilot::improves(world, items.back()), low = d2d::autopilot::worn_down(world), lost = d2d::autopilot::weapon_failing(world);
    assert(swaps && low && !lost);
    items.back().quantity = 3;
    const bool out = d2d::autopilot::weapon_failing(world);
    assert(out);

    // A smith fills the emptier first, the spare too.
    const auto* town = data->town_of(d2d::rules::level_ids::kRogueEncampment);
    assert(town);
    const auto smith = std::ranges::find_if(town->npcs, [](const auto& npc) { return npc.hc_idx == d2d::rules::monster_ids::kCharsi; });
    assert(smith != town->npcs.end());
    store.npc = int(smith - town->npcs.begin());
    const int first = d2d::autopilot::mend_want(world, store, 50000);
    items.back().quantity = 60;
    const int second = d2d::autopilot::mend_want(world, store, 50000);
    items.front().quantity = 60;
    const int none = d2d::autopilot::mend_want(world, store, 50000);
    assert(first == 4 && second == 1 && none == -1);
    // A full stack that's worn through is broken all the same.
    const int whole = items.front().max_durability;
    assert(whole > 0);
    items.front().durability = 0;
    const int worn_through = d2d::autopilot::mend_want(world, store, 50000);
    items.front().durability = whole;
    assert(worn_through == 1);

    // The field: four together are worth a javelin, three aren't, nor is her last handful.
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    world.level = &open;
    world.fight.enter(&open);
    std::uint32_t now = 3000 * kTickMs;
    world.tick({}, now, now - kTickMs);
    std::ranges::fill(open.walk, std::uint16_t(0));
    constexpr float kHere = 40.1f;
    const auto put = [&](int count, float off) {
        world.fight.monsters.clear();
        hero.player.x = hero.target_x = hero.player.goal_x = kHere;
        hero.player.y = hero.target_y = hero.player.goal_y = kHere;
        hero.player.walking = false;
        for (int number = 0; number < count; ++number) {
            auto& foe = world.fight.monsters.emplace_back();
            foe.type = data->monsters.by_id.at("fallen1");
            foe.id = 1000 + number;
            foe.hit_points = foe.stats.hit_points = 10000;
            foe.mode = "NU";
            foe.unit.x = kHere + off;
            foe.unit.y = kHere + float(number) * 0.3f;
        }
    };
    const auto thrown = [&] {
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        fighter.tick();
        const bool engaged = fighter.fight(world, walker, commands, 10.f);
        assert(engaged);
        return std::ranges::any_of(commands, [&](const Command& command) {
            const auto* use = std::get_if<cmd::UseSkill>(&command);
            return use && use->skill == data->skills.by_name.at("Lightning Fury"); });
    };
    put(4, 5.f);
    const bool pack = thrown();
    put(3, 5.f);
    const bool few = thrown();
    put(4, 5.f);
    items.front().quantity = d2d::autopilot::kJavelinsKept;
    const bool last = thrown();
    items.front().quantity = 60;
    assert(pack && !few && !last);

    // On her own feet with Power Strike at 12: Charged Strike's bolts strike a big one again, not a small one, and one
    // point of it does a fifth of what Power Strike does.
    const auto points = [&](const char* name, int count) {
        const auto& ids = data->skills.class_ids[std::size_t(d2d::d2s::kAmazon)];
        hero.character.stats.skills[std::size_t(std::ranges::find(ids, data->skills.by_name.at(name)) - ids.begin())] = std::uint8_t(count);
    };
    const auto strikes_with = [&](const char* foe, int charged) {
        points("Power Strike", 12);
        points("Charged Strike", charged);
        put(1, 1.f);
        world.fight.monsters.front().type = data->monsters.by_id.at(foe);
        d2d::autopilot::Fighter fresh_fighter;
        d2d::autopilot::Walker fresh_walker;
        std::vector<Command> commands;
        fresh_fighter.tick();
        static_cast<void>(fresh_fighter.fight(world, fresh_walker, commands, 10.f));
        for (const auto& command : commands)
            if (const auto* use = std::get_if<cmd::UseSkill>(&command)) return use->skill;
        return -1;
    };
    const int power = data->skills.by_name.at("Power Strike"), charged = data->skills.by_name.at("Charged Strike");
    const int early = strikes_with("fallen1", 1), early_boss = strikes_with("duriel", 1), small = strikes_with("fallen1", 8), boss = strikes_with("duriel", 8);
    std::printf("Power Strike is %d, Charged Strike %d: at 1 point a Fallen gets %d, Duriel %d; at 8 a Fallen %d, Duriel %d\n", power, charged, early, early_boss, small, boss);
    std::fflush(stdout);
    assert(early == power && early_boss == power && small == power && boss == charged);
    points("Charged Strike", 10);
    points("Power Strike", 10);

    // Ten seconds of misses, and she still strikes at the one beside her.
    put(1, 1.f);
    d2d::autopilot::Fighter fighter;
    d2d::autopilot::Walker walker;
    for (int tick = 0; tick < 250; ++tick) {
        std::vector<Command> commands;
        fighter.tick();
        static_cast<void>(fighter.fight(world, walker, commands, 10.f));
    }
    assert(!fighter.ignores(1000));
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_javelins: %s\n", error.what());
    return 1;
}
