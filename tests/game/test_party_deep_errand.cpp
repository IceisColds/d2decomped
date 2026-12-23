// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party's leader nearly dead at a Normal errand's own level (d2d's own: game.exe has no offline
// party): she stays with a follower by her to raise her, as a new game would have the whole way there again.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
#include <ds1.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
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
        character.stats.values[d2d::d2s::kLevel] = 22;
        character.stats.values[d2d::d2s::kMaxLife] = character.stats.values[d2d::d2s::kLife] = 180 << 8;
        character.stats.values[d2d::d2s::kGold] = 5000;            // neither poor nor thirsty: no other errand first
        for (int potion = 0; potion < 4; ++potion) {
            auto& drink = character.items.emplace_back();
            drink.code = "hp3";
            drink.location = d2d::d2s::item_location::kStored;
            drink.panel = d2d::d2s::item_panel::kInventory;
            drink.column = 9;
            drink.row = potion;
        }
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kSorceress, "Leader"));
    world.join(make(d2d::d2s::kPaladin, "Guard")).offline_follower = true;
    auto& lead = world.lead();
    auto& guard = *world.players[1];
    d2d::d2s::Item eye;                                  // Khalim's Eye had, his Brain is next
    eye.code = "qey";
    lead.character.items.push_back(std::move(eye));

    // Whether she leaves the game at a fifth of her life, a skeleton beside her.
    const auto leaves = [&](int level_id) {
        const Level* level = data->level(level_id);
        assert(level);
        const auto [spot_x, spot_y] = level->nearest_free(float(level->ds1.width()) / 2, float(level->ds1.height()) / 2);
        world.act_as(lead);
        world.arrive(level, spot_x, spot_y, "the test");
        guard.player.x = lead.player.x;
        guard.player.y = lead.player.y;
        world.fight.monsters.clear();
        auto beast = make_monster(*data, 0, lead.player.x + 1.5f, lead.player.y, rng, 0, true, 1, level->id);
        beast.aware = true;
        world.fight.add_monster(std::move(beast), world.level);
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        lead.character.stats.values[d2d::d2s::kLife] = lead.character.stats.get(d2d::d2s::kMaxLife);
        const auto well = brain.tick_party(world);
        assert(well.action == d2d::autopilot::ClientAction::none && well.status.objective == "Khalim's Brain");
        lead.character.stats.values[d2d::d2s::kLife] = lead.character.stats.get(d2d::d2s::kMaxLife) / 5;
        return brain.tick_party(world).action == d2d::autopilot::ClientAction::save_and_restart;
    };
    constexpr int kFlayerJungle = 78, kFlayerDungeon3 = 91;
    assert(!leaves(kFlayerDungeon3));
    std::puts("OK: she stays by the chest with a follower to raise her");
    assert(leaves(kFlayerJungle));
    std::puts("OK: on the way there she leaves");
    lead.character.header.status |= 0x04;                // hardcore
    assert(lead.character.header.hardcore() && leaves(kFlayerDungeon3));
    lead.character.header.status &= ~0x04;
    world.act_as(guard);
    world.become_ghost(guard);
    world.act_as(lead);
    assert(leaves(kFlayerDungeon3));
    std::puts("OK: hardcore, or with no one up to raise her, she leaves");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_deep_errand: %s\n", error.what());
    return 1;
}
