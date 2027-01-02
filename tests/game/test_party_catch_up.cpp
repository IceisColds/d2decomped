// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// An offline party hero who can't get back to the leader jumps beside them, as
// a hireling does (Brain::assist, World::catch_up: d2d's own, game.exe has no
// offline party). A hero held in place five cells away (its walks never
// applied) is beside the leader within four seconds, and not before two. So is
// one pacing 1.7 cells back and forth, getting nowhere. A
// hero walking back on open ground never jumps. One channelling a revival
// stays where it is.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <optional>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

namespace {

constexpr int kSecond = 1000 / int(kTickMs);

float apart(const World::Player& one, const World::Player& other) {
    return std::hypot(one.player.x - other.player.x, one.player.y - other.player.y);
}

void place(World::Player& player, float spot_x, float spot_y) {
    player.player.x = spot_x;
    player.player.y = spot_y;
    player.player.walking = false;
    player.player.path.clear();
    player.target_x = player.player.goal_x = spot_x;
    player.target_y = player.player.goal_y = spot_y;
}

// A hero's spot `cells` from the leader along x, with a clear walk between.
std::optional<std::pair<float, float>> open_spot(const Level& level, float leader_x, float leader_y, float cells) {
    for (const float sign : { 1.f, -1.f }) {
        const float spot_x = leader_x + sign * cells;
        if (!level.unit_blocked(spot_x, leader_y)
            && d2d::autopilot::clear_line(level, spot_x, leader_y, leader_x, leader_y, d2d::autopilot::kWalkMask))
            return std::pair{ spot_x, leader_y };
    }
    return std::nullopt;
}

}  // namespace

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) { std::printf("SKIP: no d2data.mpq\n"); return D2D_TEST_SKIPPED; }
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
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
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(6, "Leader"));
    auto& member = world.join(make(3, "Galen"));
    member.offline_follower = true;
    auto& leader = world.lead();
    const auto start = open_spot(*world.level, leader.player.x, leader.player.y, 5.f);
    assert(start && "no open spot five cells from the leader");

    // Held in place: the hero's orders are made but never carried out.
    {
        place(member, start->first, start->second);
        d2d::autopilot::Brain brain;
        int beside = -1;
        for (int tick = 0; tick < 6 * kSecond && beside < 0; ++tick) {
            std::vector<Order> orders;
            brain.assist(world, member, orders);
            assert(world.actor == &world.lead());
            if (apart(member, leader) <= 1.6f) beside = tick;
        }
        std::printf("held hero beside the leader after %d ticks\n", beside);
        assert(beside >= 2 * kSecond && beside <= 4 * kSecond);
    }

    // Pacing 1.7 cells back and forth, 20 ticks each way.
    {
        d2d::autopilot::Brain brain;
        int beside = -1;
        for (int tick = 0; tick < 6 * kSecond && beside < 0; ++tick) {
            const int step = tick % 40;
            place(member, start->first + 1.7f * float(step < 20 ? step : 40 - step) / 20.f, start->second);
            assert(apart(member, leader) > 2.8f);
            std::vector<Order> orders;
            brain.assist(world, member, orders);
            if (apart(member, leader) <= 1.6f) beside = tick;
        }
        std::printf("pacing hero beside the leader after %d ticks\n", beside);
        assert(beside >= 2 * kSecond && beside <= 4 * kSecond);
    }

    // Walking back on open ground: never a jump.
    {
        place(member, start->first, start->second);
        d2d::autopilot::Brain brain;
        std::uint32_t now = 60 * kTickMs;
        for (int tick = 0; tick < 6 * kSecond; ++tick, now += kTickMs) {
            const float before_x = member.player.x, before_y = member.player.y;
            std::vector<Order> orders;
            brain.assist(world, member, orders);
            assert(std::hypot(member.player.x - before_x, member.player.y - before_y) < 0.01f);
            world.tick(orders, now + kTickMs, now);
        }
        std::printf("walking hero ended %.1f cells from the leader\n", double(apart(member, leader)));
        assert(apart(member, leader) <= 3.f);
    }

    // Channelling a revival: stays put.
    {
        place(member, start->first, start->second);
        member.raising = leader.id;
        d2d::autopilot::Brain brain;
        for (int tick = 0; tick < 6 * kSecond; ++tick) {
            std::vector<Order> orders;
            brain.assist(world, member, orders);
        }
        assert(std::hypot(member.player.x - start->first, member.player.y - start->second) < 0.01f);
        member.raising = -1;
    }

    // A monster 4.5 cells off a standing leader, and one 6.5 off, where a
    // caster leading kills from: the hero goes to it and stays on it, neither
    // pulled back to the leader's side nor jumped there.
    std::uint32_t now = 3000 * kTickMs;
    for (const float foe_x : { 44.5f, 46.5f }) {
        Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
        std::ranges::fill(open.walk, std::uint16_t(0));
        world.level = &open;
        world.fight.enter(&open);
        now += 10 * kSecond * kTickMs;                              // the last swing done with
        world.tick({}, now, now - kTickMs);
        place(leader, 40.f, 40.f);
        place(member, 41.f, 40.f);
        using MonType = decltype(data->monsters.types)::value_type;
        const auto kind = std::ranges::find_if(data->monsters.types, [](const MonType& row) { return row.is_att && row.size == 1; });
        assert(kind != data->monsters.types.end());
        Monster foe;
        foe.type = int(kind - data->monsters.types.begin());
        foe.id = 0x7ffff0;
        foe.hit_points = foe.stats.hit_points = 100000;
        foe.mode = "NU";
        foe.stun_until = ~0u;                                       // it stands and doesn't strike back
        world.fight.monsters.clear();
        world.fight.monsters.push_back(std::move(foe));
        world.fight.monsters[0].unit.x = foe_x;
        world.fight.monsters[0].unit.y = 40.f;
        d2d::autopilot::Brain brain;
        int pulled = 0;
        bool out = false;
        for (int tick = 0; tick < 8 * kSecond; ++tick, now += kTickMs) {
            const float before_x = member.player.x, before_y = member.player.y;
            std::vector<Order> orders;
            brain.assist(world, member, orders);
            world.tick(orders, now + kTickMs, now);
            assert(std::hypot(member.player.x - before_x, member.player.y - before_y) < 1.f);   // no jump
            const float off = apart(member, leader);
            if (off > 3.f) out = true;
            else if (out && off < 2.5f) { out = false; ++pulled; }
            place(leader, 40.f, 40.f);                              // the leader stands
        }
        const float at_foe = std::hypot(member.player.x - foe_x, member.player.y - 40.f);
        std::printf("fighting hero: %d pulls back, %.1f cells from the monster, its life %d\n", pulled, double(at_foe),
                    world.fight.monsters[0].hit_points);
        assert(pulled == 0);
        assert(at_foe <= 2.f && world.fight.monsters[0].hit_points < 100000);
    }
    std::printf("party_catch_up: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "party_catch_up: %s\n", error.what());
    return 1;
}
