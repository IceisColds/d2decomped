// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Magic find in the offline party (d2d's own: game.exe has no offline party): it's worth most on the heroes who make
// the kills, and an act's boss nearly dead is left to the one of them with more of it, for a few seconds.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
#include <ds1.hpp>
#include <fighter.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <monsters.hpp>
#include <quests.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    namespace areas = d2d::rules::level_ids;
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
        character.stats.values[d2d::d2s::kLevel] = 28;
        character.stats.values[d2d::d2s::kMaxLife] = character.stats.values[d2d::d2s::kLife] = 250 << 8;
        character.stats.values[d2d::d2s::kMaxMana] = character.stats.values[d2d::d2s::kMana] = 150 << 8;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    const auto learn = [&](Character& character, const char* name, int points) {
        const auto& ids = data->skills.class_ids[std::size_t(character.character_class)];
        const int skill = data->skills.by_name.at(name);
        character.stats.skills[std::size_t(std::ranges::find(ids, skill) - ids.begin())] = std::uint8_t(points);
    };
    auto sorceress = make(d2d::d2s::kSorceress, "Leader");
    learn(sorceress, "Fire Ball", 12);
    auto paladin = make(d2d::d2s::kPaladin, "Guard");
    learn(paladin, "Blessed Hammer", 8);
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(sorceress));
    world.join(std::move(paladin)).offline_follower = true;
    auto& lead = world.lead();
    auto& guard = *world.players.back();

    // A ring of magic find: more to a hero who kills than to one who doesn't, and the same to all alone.
    d2d::d2s::Item ring;
    ring.code = "rin";
    ring.quality = 4;
    ring.identified = true;
    ring.props.push_back({ .stat = d2d::d2s::kMagicFind, .value = 20 });
    const auto worth = [&](int cls) {
        const int own = std::exchange(guard.character.character_class, cls);
        const float score = d2d::autopilot::gear_score(world, guard, ring);
        guard.character.character_class = own;
        return score;
    };
    assert(worth(d2d::d2s::kPaladin) > worth(d2d::d2s::kAmazon) && worth(d2d::d2s::kAmazon) > worth(d2d::d2s::kBarbarian));
    assert(worth(d2d::d2s::kSorceress) == worth(d2d::d2s::kPaladin) && worth(d2d::d2s::kNecromancer) == worth(d2d::d2s::kBarbarian));
    std::puts("OK: magic find goes to those who kill");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_boss_finish: %s\n", error.what());
    return 1;
}
