// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party lands with its leader's Teleport (d2d's own: deviations.md 39, World::party_teleport);
// switched off, they come after by themselves and the leader isn't held back. The leader's walk through the Countess's first cellar
// (Walker::set_jumps) takes less than half as long with it and keeps two fifths of the mana. It doesn't jump away
// from a hero who's down.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <walker.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iterator>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660, kCellar = 21, kMostTicks = 4000;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    set_map_seed(*data, seed, 0);
    d2d::rules::Rng rng(seed);
    const int teleport = data->skills.by_name.find("Teleport")->second;
    const auto make = [&](int cls, const char* name) {
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        const auto& ids = data->skills.class_ids[std::size_t(cls)];
        if (const auto slot = std::ranges::find(ids, teleport); slot != ids.end()) character.stats.skills[std::size_t(slot - ids.begin())] = 1;
        for (const int life : { d2d::d2s::kLife, d2d::d2s::kMaxLife, d2d::d2s::kMana, d2d::d2s::kMaxMana }) character.stats.values[life] = 2000 << 8;
        character.stats.values[d2d::d2s::kLevel] = 40;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    const auto* tower = data->level(20);
    const auto* cellar = data->level(kCellar);
    assert(tower && cellar);

    // The ticks from the way in to the way down.
    const auto walk = [&](bool jumps, bool party_teleport, bool fallen = false) {
        World world(&*data, -1, -1);
        world.party_teleport = party_teleport;
        world.enter(make(d2d::d2s::kSorceress, "Leader"));
        auto& friend_of = world.join(make(d2d::d2s::kPaladin, "Friend"));
        friend_of.offline_follower = true;
        world.act_as(world.lead());
        // In by the warp up, out by the one down.
        const auto way_in = std::ranges::find(cellar->warps, 20, &LevelWarp::destination), way_down = std::ranges::find(cellar->warps, kCellar + 1, &LevelWarp::destination);
        assert(way_in != cellar->warps.end() && way_down != cellar->warps.end());
        const auto [start_x, start_y] = cellar->nearest_free(way_in->unit_x, way_in->unit_y);
        world.arrive(cellar, start_x, start_y, "Cellar");
        friend_of.ghost = fallen;
        auto& lead = world.lead();
        d2d::autopilot::Walker walker;
        d2d::autopilot::Brain helper;
        walker.set_jumps(jumps);
        std::uint32_t now = 1000;
        int ticks = 0, hops = 0;
        for (; ticks < kMostTicks && world.level == cellar; ++ticks, now += kTickMs) {
            std::vector<Order> orders;
            std::vector<Command> commands;
            static_cast<void>(walker.through(world, commands, int(way_down - cellar->warps.begin())));
            for (auto& command : commands) orders.push_back({ lead.id, std::move(command) });
            if (!fallen) helper.assist(world, friend_of, orders);
            const float from_x = lead.player.x, from_y = lead.player.y;
            world.fight.monsters.clear();
            world.tick(orders, now + kTickMs, now);
            if (world.level != cellar) break;
            if (std::hypot(lead.player.x - from_x, lead.player.y - from_y) < 2.f) continue;
            ++hops;
            assert(!party_teleport || std::hypot(friend_of.player.x - lead.player.x, friend_of.player.y - lead.player.y) < 2.5f);
            assert(lead.character.stats.get(d2d::d2s::kMana) * 10 >= lead.character.stats.get(d2d::d2s::kMaxMana) * 4);
        }
        std::printf("jumps %d, party_teleport %d: %d ticks, %d jumps\n", int(jumps), int(party_teleport), ticks, hops);
        std::fflush(stdout);
        return std::pair{ ticks, hops };
    };
    const auto jumped = walk(true, true);
    assert(jumped.first < kMostTicks && jumped.second > 2);
    const auto held = walk(true, false);
    assert(held.first <= jumped.first && held.second == jumped.second);
    const auto walked = walk(false, true);
    assert(walked.second == 0 && walked.first < kMostTicks && jumped.first * 2 < walked.first);
    assert(walk(true, true, true).second == 0);
    std::puts("OK: the party lands with its leader");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_teleport: %s\n", error.what());
    return 1;
}
