// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party's leader on her way past shrines, wells and chests (d2d's own: game.exe has no offline party):
// which she uses, and which she leaves.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
#include <ds1.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <object_ids.hpp>
#include <quests.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <vector>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    namespace operate_fn = d2d::rules::operate_fn;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660, kColdPlains = 3;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    set_map_seed(*data, seed, 0);

    // Whether she's used an object of that kind four cells off within ten seconds.
    const auto uses = [&](int operate, auto&& set_up) {
        d2d::rules::Rng rng(seed);
        auto fresh = new_character(*data, d2d::d2s::kSorceress, "Leader", false, true, rng);
        Character character;
        character.name = "Leader";
        character.character_class = d2d::d2s::kSorceress;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        character.stats.values[d2d::d2s::kLevel] = 12;
        character.stats.values[d2d::d2s::kGold] = 5000;
        character.stats.values[d2d::d2s::kMaxLife] = character.stats.values[d2d::d2s::kLife] = 300 << 8;
        character.stats.values[d2d::d2s::kMaxMana] = character.stats.values[d2d::d2s::kMana] = 200 << 8;
        for (int potion = 0; potion < 4; ++potion) {
            auto& drink = character.items.emplace_back();
            drink.code = "hp2";
            drink.location = d2d::d2s::item_location::kStored;
            drink.panel = d2d::d2s::item_panel::kInventory;
            drink.column = 9;
            drink.row = potion;
        }
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = character.expansion = true;
        World world(&*data, -1, -1);
        world.enter(std::move(character));
        d2d::rules::quest::set(world.quests(), d2d::rules::DenQuest::kQuest, 0);      // or she's off home to Akara
        const Level* plains = data->level(kColdPlains);
        assert(plains);
        auto& objects = const_cast<Level*>(plains)->npcs;
        const auto kept = objects;
        objects.clear();
        const auto [spot_x, spot_y] = plains->nearest_free(float(plains->ds1.width()) / 2, float(plains->ds1.height()) / 2);
        const auto [object_x, object_y] = plains->nearest_free(spot_x + 5, spot_y);
        Npc placed;
        placed.root = "objects";
        placed.operate_fn = operate;
        placed.x = object_x;
        placed.y = object_y;
        objects.push_back(std::move(placed));
        const int index = 0;
        auto& object = objects.front();
        world.arrive(plains, spot_x, spot_y, "the test");
        world.swap_npcs(nullptr);
        std::uint32_t now = 1000;
        set_up(world, object);
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        bool used = false;
        for (int tick = 0; tick < 250 && !used; ++tick, now += kTickMs) {
            world.fight.monsters.clear();
            world.act_as(world.lead());
            std::vector<Order> orders;
            for (auto& command : brain.tick_party(world).commands) orders.push_back({ world.lead().id, std::move(command) });
            world.tick(orders, now + kTickMs, now);
            const auto drunk = world.doors.find({ plains, index });
            used = world.operated.contains({ plains, index }) || (operate == operate_fn::kWell && drunk != world.doors.end() && drunk->second.mode > 0);
        }
        objects = kept;
        return used;
    };
    const auto shrine = [&](int code) {
        return std::pair{ operate_fn::kShrine, int(std::ranges::find(data->shrines, code, &d2d::rules::ShrineRow::code) - data->shrines.begin()) };
    };
    const auto passes_by = [&](int code, auto&& set_up) {
        const auto [operate, row] = shrine(code);
        return uses(operate, [&, row = row](World& world, Npc& object) { object.shrine = row; set_up(world); });
    };
    const auto as_is = [](World&) {};
    const auto boosted = [&](int code) {
        return [&data, row = shrine(code).second](World& world) { static_cast<void>(data); world.lead().boost = { row, {}, 10'000'000, 1 }; };
    };

    const auto in_nightmare = [](World& world) {
        for (int each = 0; each < 3; ++each) world.lead().character.header.difficulty[std::size_t(each)] = each == 1 ? 0x80 : each < 1 ? 4 : 0;
        d2d::rules::quest::set(world.quests(), d2d::rules::DenQuest::kQuest, 0);
    };
    assert(uses(operate_fn::kChest, [&](World& world, Npc&) { in_nightmare(world); }));
    assert(!uses(operate_fn::kChest, [&](World& world, Npc& chest) { in_nightmare(world); chest.locked = true; }));
    assert(!uses(operate_fn::kChest, [](World&, Npc&) {}));
    std::puts("OK: she opens a chest from Nightmare on, and leaves a locked one");
    assert(passes_by(15, as_is) && passes_by(12, as_is) && passes_by(13, as_is) && passes_by(18, in_nightmare));
    assert(!passes_by(18, as_is));
    assert(!passes_by(19, as_is) && !passes_by(20, as_is) && !passes_by(21, as_is) && !passes_by(22, as_is) && !passes_by(14, as_is));
    std::puts("OK: experience, skill and mana shrines, a gem's from Nightmare on, not the ones that hurt");
    assert(passes_by(15, boosted(12)) && !passes_by(12, boosted(15)) && !passes_by(15, boosted(15)));
    std::puts("OK: a boost isn't given up for a lesser one");
    assert(!passes_by(1, as_is) && passes_by(1, [](World& world) { world.lead().character.stats.values[d2d::d2s::kMana] = 70 << 8; }));
    assert(!uses(operate_fn::kWell, [](World&, Npc&) {}));
    assert(uses(operate_fn::kWell, [](World& world, Npc&) { world.lead().character.stats.values[d2d::d2s::kMana] = 70 << 8; }));
    std::puts("OK: a refill or a well only when she's short");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_wayside: %s\n", error.what());
    return 1;
}
