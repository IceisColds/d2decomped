// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party's followers and a crowd (d2d's own: game.exe has no offline party): with six monsters about the
// leader they let it come to them, and each has fewer on it; fewer they go out to meet. Not in Normal, nor
// when it's what the leader is fighting; and with its own dead one goes for the next, not back to the leader.

#include <autopilot.hpp>
#include <character_store.hpp>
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
    std::ranges::fill(open.walk, std::uint16_t(0));       // the tick laid its rooms again
    world.fight.monsters.clear();
    const auto fallen = data->monsters.by_id.find("fallen1");
    assert(fallen != data->monsters.by_id.end());
    const auto put = [&](float offset, float down) {
        auto& foe = world.fight.monsters.emplace_back();
        foe.type = fallen->second;
        foe.id = 1000 + int(world.fight.monsters.size());
        foe.hit_points = foe.stats.hit_points = 10000;
        foe.mode = "NU";
        foe.unit.x = 40.f + offset;
        foe.unit.y = 40.f + down;
    };
    float out = 0;                                     // how far from the leader the guard is already
    // Whether the guard goes for one that far off, with `others` more beyond any follower's reach.
    const auto goes = [&](float offset, int others) {
        world.act_as(leader);
        place(leader, 40.f, 40.f);
        place(guard, 40.f + out, 41.f);
        world.fight.monsters.clear();
        put(offset, 0.f);
        for (int index = 0; index < others; ++index) put(-8.f, float(index));
        d2d::autopilot::Brain brain;
        std::vector<Order> orders;
        for (int tick = 0; tick < 6; ++tick) brain.assist(world, guard, orders);
        return std::ranges::any_of(orders, [&](const Order& order) {
            const auto* move = std::get_if<cmd::Move>(&order.command);
            return std::holds_alternative<cmd::UseSkill>(order.command) || (move && move->x > 41.f + out);
        });
    };
    assert(goes(6.f, 0));
    assert(goes(6.f, 4));
    assert(goes(6.f, 5));                              // the sixth makes it a crowd, but not in Normal
    leader.character.header.difficulty = { 0, 0x80, 0 };
    assert(!goes(6.f, 5));
    // What the leader is at is fought all the same, however far off.
    leader.pmode = kModeSC;
    leader.cast_x = 46.f;
    leader.cast_y = 40.f;
    assert(goes(6.f, 5));
    leader.character.header.difficulty = { 0x80, 0, 0 };
    leader.cast_x = 52.f;
    assert(goes(12.f, 0));
    // Round a wall too, not only what he has a clear line to.
    const int across = open.ds1.width() * 5;
    for (int down = 190; down <= 215; ++down) open.walk[std::size_t(down) * std::size_t(across) + 230] = 0x0005;
    assert(goes(12.f, 0));
    std::ranges::fill(open.walk, std::uint16_t(0));
    leader.pmode = -1;
    assert(!goes(12.f, 0));                            // nobody's at it: out of reach
    // Six cells out, his target dead: the next one before the walk back.
    out = 6.f;
    assert(goes(9.f, 0));
    assert(goes(3.f, 5));                              // what has come up is fought
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_crowd: %s\n", error.what());
    return 1;
}
