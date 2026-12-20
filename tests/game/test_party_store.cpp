// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// A player joined with a store of their own (World::join's `store`, the offline
// party's "<leader>-party" folder) is saved there, and only there: the leader's
// save stays in the World's store, and the party hero's .d2s never lands in the
// character list's folder. A player joined without one is saved in the World's.

#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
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

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) { std::printf("SKIP: no d2data.mpq\n"); return D2D_TEST_SKIPPED; }
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data && data->item_tables);
    d2d::rules::Rng rng(seed);
    auto make = [&](int cls, const char* name) {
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

    const auto dir = fs::temp_directory_path() / ("d2d_party_store_" + std::to_string(seed));
    fs::remove_all(dir);
    const CharacterStore saves{ dir / "save", &*data->item_tables };
    const CharacterStore party{ dir / "save" / "Assassin-party", &*data->item_tables };
    fs::create_directories(party.dir);

    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.characters = &saves;
    world.enter(make(6, "Assassin"));
    auto& galen = world.join(make(3, "Galen"), false, &party);
    auto& rurik = world.join(make(4, "Rurik"));
    assert(world.store_of(world.lead()) == &saves);
    assert(world.store_of(galen) == &party);
    assert(world.store_of(rurik) == &saves);

    for (const auto& player : world.players) {
        world.act_as(*player);
        const auto why = world.save();
        std::printf("save %s: \"%s\"\n", player->character.name.c_str(), why.c_str());
        assert(why.empty());
    }
    world.act_as(world.lead());

    assert(fs::exists(saves.path("Assassin")));
    assert(fs::exists(party.path("Galen")));
    assert(!fs::exists(saves.path("Galen")));              // not in the character list
    assert(fs::exists(saves.path("Rurik")));               // no store of their own: the World's
    assert(!fs::exists(party.path("Rurik")));

    // Leaving saves them where they belong too.
    fs::remove(party.path("Galen"));
    assert(world.leave(galen.id).empty());
    assert(fs::exists(party.path("Galen")));
    assert(!fs::exists(saves.path("Galen")));

    fs::remove_all(dir);
    std::printf("party_store: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "party_store: %s\n", error.what());
    return 1;
}
