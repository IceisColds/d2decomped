// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Down to the mana kept in reserve, the leader of a party doesn't stand and wait for more: what a follower is on is left
// to them, and the way goes on. Alone, in Hell, or where all have to fall, the Sorceress holds; an Amazon fights on with
// what's in her hand.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <fighter.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <walker.hpp>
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

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4661;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    set_map_seed(*data, seed, 1);
    d2d::rules::Rng rng(seed);
    const auto make = [&](int cls, const char* name) {
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        character.stats.values[d2d::d2s::kMaxLife] = character.stats.values[d2d::d2s::kLife] = 1000 << 8;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kSorceress, "Lyra"));
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    open.id = d2d::rules::level_ids::kTravincal;
    world.level = &open;
    world.fight.enter(&open);
    const std::uint32_t now = 3000 * kTickMs;
    world.tick({}, now, now - kTickMs);

    world.join(make(d2d::d2s::kPaladin, "Galen")).offline_follower = true;

    const int fallen = data->monsters.by_id.at("zombie1");
    struct Stand { int hero_class = d2d::d2s::kSorceress, difficulty = 0; bool sweep = false, helped = true; };
    // Whether a fight four cells off, with the mana low, keeps the leader there, and with how many orders.
    const auto fights = [&](const Stand& stand) {
        auto& hero = world.lead();
        world.act_as(hero);
        world.fight.monsters.clear();
        hero.player.walking = false;
        hero.pmode = -1;
        hero.character.character_class = stand.hero_class;
        hero.character.header.difficulty = { 0, 0, 0 };
        hero.character.header.difficulty[std::size_t(stand.difficulty)] = 0x80;
        assert(hero.character.header.active_difficulty() == stand.difficulty);
        hero.character.stats.values[d2d::d2s::kMaxMana] = 100 << 8;
        hero.character.stats.values[d2d::d2s::kMana] = 20 << 8;
        std::ranges::fill(hero.character.stats.skills, std::uint8_t(1));
        std::erase_if(hero.character.items, [](const auto& item) { return item.code.starts_with("mp") || item.code.starts_with("rv"); });
        hero.player.x = hero.target_x = 40.f;
        hero.player.y = hero.target_y = 40.f;
        auto& helper = world.players.back()->player;
        assert(world.here(*world.players.back()));
        helper.x = stand.helped ? 45.f : 60.f;
        helper.y = 40.f;
        auto& foe = world.fight.monsters.emplace_back(make_monster(*data, fallen, 44.f, 40.f, rng, 1));
        foe.id = 1000;
        d2d::autopilot::Walker walker;
        d2d::autopilot::Fighter fighter;
        std::vector<Command> commands;
        bool busy = false;
        for (int tick = 0; tick < 3; ++tick) { fighter.tick(); busy = fighter.fight(world, walker, commands, 10.f, -1, stand.sweep); }
        std::printf("class %d difficulty %d sweep %d helped %d: busy %d, %d orders\n", stand.hero_class, stand.difficulty, int(stand.sweep), int(stand.helped), int(busy), int(commands.size()));
        std::fflush(stdout);
        return std::pair{ busy, commands.size() };
    };
    assert(!fights({}).first);
    assert(fights({ .sweep = true }).first);
    assert(fights({ .difficulty = 2 }).first);
    assert(fights({ .helped = false }).first);
    const auto [busy, orders] = fights({ .hero_class = d2d::d2s::kAmazon });
    assert(busy && orders > 0);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_out_of_mana: %s\n", error.what());
    return 1;
}
