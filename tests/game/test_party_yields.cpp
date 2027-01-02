// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A follower worn down to under a third of its life with no healing left stood
// in the melee till it died: most of the deaths in the Throne of Destruction.
// It steps out and stays out. One with a potion, or the leader, fights on.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

namespace {

void place(World::Player& player, float spot_x, float spot_y) {
    player.player.x = spot_x;
    player.player.y = spot_y;
    player.player.walking = false;
    player.player.path.clear();
    player.target_x = player.player.goal_x = spot_x;
    player.target_y = player.player.goal_y = spot_y;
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
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(4, "Leader"));
    auto& guard = world.join(make(4, "Guard"));
    guard.offline_follower = true;
    auto& leader = world.lead();

    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    const std::uint32_t now = 3000 * kTickMs;
    world.tick({}, now, now - kTickMs);
    world.fight.monsters.clear();
    auto& foe = world.fight.monsters.emplace_back();
    const auto fallen = data->monsters.by_id.find("fallen1");
    assert(fallen != data->monsters.by_id.end());
    foe.type = fallen->second;
    foe.id = 1000;
    foe.hit_points = foe.stats.hit_points = 10000;
    foe.mode = "NU";
    foe.unit.y = 40.f;
    const auto decide = [&](World::Player& hero, int life, float offset) {
        world.act_as(hero);
        place(leader, 40.f, 40.f);
        place(guard, 40.f, 40.f);
        foe.unit.x = 40.f + offset;
        auto& stats = hero.character.stats.values;
        stats[d2d::d2s::kMaxLife] = 100 << 8;
        stats[d2d::d2s::kLife] = life << 8;
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        fighter.tick();
        const bool engaged = fighter.fight(world, walker, commands, 10.f);
        assert(engaged);
        return commands;
    };
    const auto strikes = [](const std::vector<Command>& commands) {
        return commands.size() == 1 && std::holds_alternative<cmd::UseSkill>(commands.front());
    };
    // With the potions it starts with it fights on, however hurt.
    assert(strikes(decide(guard, 25, 1.f)));
    for (const auto& player : world.players)
        std::erase_if(player->character.items, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_potion(item.code); });
    assert(strikes(decide(guard, 50, 1.f)));
    assert(strikes(decide(leader, 25, 1.f)));
    const auto pressed = decide(guard, 25, 1.f);
    assert(pressed.size() == 1);
    const auto* move = std::get_if<cmd::Move>(&pressed.front());
    assert(move && move->x < 38.f);
    // Out of its reach, it doesn't walk back in.
    assert(decide(guard, 25, 5.f).empty());
    assert(!decide(guard, 50, 5.f).empty());
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_yields: %s\n", error.what());
    return 1;
}
