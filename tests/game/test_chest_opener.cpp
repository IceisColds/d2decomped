// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// Who opened a chest counts for its drops as a killer does (FUN_00585b90's
// ctx +8): their party on the level, magic find and gold find; a stash's
// opener is kept till its round (FUN_00552b10). Needs the data.

#include <ai.hpp>
#include <character.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_builder.hpp>
#include <level_ids.hpp>
#include <npc.hpp>
#include <object_ids.hpp>
#include <rules.hpp>
#include <spawning.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* mpq_dir = std::getenv("D2_MPQ_DIR");
    const char* home = std::getenv("HOME");
    const fs::path data_dir = mpq_dir ? fs::path(mpq_dir) : fs::path(home ? home : "") / "Workspace/private/diablo2";
    if (!fs::exists(data_dir / "d2data.mpq")) { std::printf("SKIP: no d2data.mpq in %s\n", data_dir.string().c_str()); return D2D_TEST_SKIPPED; }
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    auto data = load_game_data(data_dir, patch ? fs::path(patch) : fs::path{}, 0x1234);
    assert(data);
    if (!data->patched) { std::printf("SKIP: needs the 1.14d data (D2_PATCH_INSTALLER)\n"); return D2D_TEST_SKIPPED; }
    const auto* forest = data->level(d2d::rules::level_ids::kSpiderForest);
    if (!forest || !data->builder) { std::printf("SKIP: levels not built\n"); return D2D_TEST_SKIPPED; }

    d2d::rules::Rng rng(7);
    constexpr int kSorceress = 1;
    auto made = new_character(*data, kSorceress, "Headless", false, true, rng);
    Character character;
    character.character_class = kSorceress;
    character.name = "Headless";
    character.header = made.header;
    character.stats = made.stats;
    character.items = made.items;
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    World world(&*data, -1, -1);
    world.enter(character);

    // Object `id` alone on a copy of the forest.
    const auto alone = [&](int id) {
        Level one = *forest;
        one.npcs.clear();
        auto seed = d2d::rules::Rng(99);
        add_object(*data, data->builder->objects, data->builder->obj_row, one, id, 60, 60, seed);
        assert(one.npcs.size() == 1);
        one.npcs[0].trap = 0;
        one.npcs[0].preoperated = one.npcs[0].locked = false;
        return one;
    };
    struct Haul { int items = 0, magic = 0; std::int64_t gold = 0; };
    // What the actor's 300 openings of `where`'s object drop, the same seeds each time.
    const auto haul = [&](Level& where, const auto& after) {
        Haul total;
        auto& opener = *world.actor;
        world.level = &where;
        world.npc_states = npc_start(where);
        world.each_player([&](World::Player& player) {
            player.player.x = where.npcs[0].x + 0.2f;
            player.player.y = where.npcs[0].y;
        });
        world.act_as(opener);
        for (std::uint32_t seed = 1; seed <= 300; ++seed) {
            world.operated.clear();
            world.object_events.clear();
            world.loot.ground.clear();
            where.npcs[0].seed = d2d::rules::Rng{ seed };
            world.fight.spawning.objects = d2d::rules::Rng{ seed };
            world.fight.spawning.game = d2d::rules::Rng{ seed };
            world.operate(0, 1000 * kTickMs);
            after();
            for (const auto& ground : world.loot.ground) {
                ++total.items;
                total.magic += ground.item.quality >= 4 ? 1 : 0;
                total.gold += ground.gold;
            }
        }
        return total;
    };
    const auto nothing = [] {};
    constexpr int kLargeChest = 5, kStash = 186;
    Level chest = alone(kLargeChest);
    Level stash = alone(kStash);
    assert(chest.npcs[0].operate_fn == 4 && stash.npcs[0].operate_fn == d2d::rules::operate_fn::kJungleStash);
    auto& opener = *world.actor;
    opener.party = -1;

    // Two more players: counted by half with no party, whole in the opener's.
    const auto single = haul(chest, nothing);
    world.fight.players_setting = 3;
    const auto three = haul(chest, nothing);
    world.fight.players_setting = 0;
    for (int more = 0; more < 2; ++more) {
        auto& other = world.add_player();
        other.character = opener.character;
        other.party = -1;
    }
    const auto strangers = haul(chest, nothing);
    for (const auto& player : world.players) player->party = 1;
    const auto party = haul(chest, nothing);
    std::printf("items: one %d, /players 3 %d, two strangers %d, their party %d\n", single.items, three.items, strangers.items, party.items);
    assert(single.items > 0 && three.items > single.items * 5 / 4);
    assert(strangers.items == three.items && party.items > strangers.items);

    // The opener's finds, not another's: the same picks, better made.
    d2d::d2s::Item cap;
    cap.code = "cap";
    cap.location = d2d::d2s::item_location::kEquipped;
    cap.slot = 1;
    cap.max_durability = cap.durability = 50;
    cap.identified = true;
    cap.props = { { .stat = d2d::d2s::kMagicFind, .value = 600 }, { .stat = d2d::d2s::kGoldFind, .value = 300 } };
    auto& other = *world.players.back();
    other.character.items.push_back(cap);
    const auto others_cap = haul(chest, nothing);
    assert(others_cap.items == party.items && others_cap.magic == party.magic && others_cap.gold == party.gold);
    world.act_as(other);
    const auto lucky = haul(chest, nothing);
    std::printf("magic %d -> %d, gold %lld -> %lld\n", party.magic, lucky.magic, static_cast<long long>(party.gold), static_cast<long long>(lucky.gold));
    assert(lucky.magic > party.magic && lucky.gold > party.gold * 2);

    // A stash's round comes frames later: still its opener's, whoever acts then.
    const auto later = [&] {
        world.act_as(opener);
        world.object_events_frame(1100 * kTickMs);
        assert(world.actor == &opener && world.object_events.empty());
    };
    world.act_as(opener);
    const auto plain_stash = haul(stash, later);
    world.act_as(other);
    // haul's openings are the actor's: `later` hands the turn back to them.
    const auto lucky_stash = haul(stash, [&] { later(); world.act_as(other); });
    std::printf("stash: magic %d -> %d, gold %lld -> %lld\n", plain_stash.magic, lucky_stash.magic, static_cast<long long>(plain_stash.gold), static_cast<long long>(lucky_stash.gold));
    assert(plain_stash.items > 0 && lucky_stash.gold > plain_stash.gold * 2);
    std::printf("OK: a chest's drops count its opener's party, magic find and gold find\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
