// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A leader whose line to what she means to shoot is clear at one step and not at the next goes round to it all
// the same. In the Frigid Highlands she turned between two ways to a cage door every tick, for minutes, till a
// new game shut the cages again.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <fighter.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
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
        character.stats.values[d2d::d2s::kLevel] = 28;
        character.stats.values[d2d::d2s::kMaxMana] = character.stats.values[d2d::d2s::kMana] = 200 << 8;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    auto sorceress = make(d2d::d2s::kSorceress, "Leader");
    const auto& ids = data->skills.class_ids[d2d::d2s::kSorceress];
    sorceress.stats.skills[std::size_t(std::ranges::find(ids, data->skills.by_name.at("Fire Ball")) - ids.begin())] = 12;
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(sorceress));
    world.join(make(d2d::d2s::kPaladin, "Guard")).offline_follower = true;
    world.act_as(world.lead());
    // A wall across, open to walk round on the right only, with a slit at x 40 to shoot through.
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    const int wide = open.ds1.width() * 5;
    for (int column = 0; column < 48 * 5; ++column)
        for (int row = 36 * 5; row < 36 * 5 + 2; ++row)
            open.walk[std::size_t(row * wide + column)] = column / 5 == 40 ? std::uint16_t(0x0001) : std::uint16_t(0xffff);
    world.level = &open;
    world.fight.enter(&open);
    world.fight.monsters.clear();
    auto& foe = world.fight.monsters.emplace_back();
    foe.type = data->monsters.by_id.at("fallen1");
    foe.id = 1000;
    foe.hit_points = foe.stats.hit_points = 10000;
    foe.mode = "NU";
    foe.unit.x = 40.5f;
    foe.unit.y = 31.5f;
    auto& hero = world.lead().player;
    d2d::autopilot::Fighter fighter;
    d2d::autopilot::Walker walker;
    // Where she's sent from there, (-1, -1) for nowhere new.
    const auto sent_to = [&](float spot_x) {
        hero.x = spot_x;
        hero.y = 41.5f;
        hero.walking = false;
        hero.path.clear();
        std::vector<Command> commands;
        fighter.tick();
        assert(fighter.fight(world, walker, commands, 14.f, 0));
        for (const auto& command : commands)
            if (const auto* move = std::get_if<cmd::Move>(&command)) return std::pair{ move->x, move->y };
        return std::pair{ -1.f, -1.f };
    };
    // Up to the slit where the line's clear, to the wall's end where it isn't.
    const auto to_slit = [](const std::pair<float, float>& way) { return way.first > 39.f && way.first < 42.f && way.second > 0 && way.second < 39.f; };
    const auto straight = sent_to(40.5f), round = sent_to(38.5f);
    std::printf("sent to %.1f, %.1f with the line clear, to %.1f, %.1f without\n", double(straight.first), double(straight.second), double(round.first), double(round.second));
    std::fflush(stdout);
    assert(to_slit(straight) && round.first > 42.f);
    // Back and forth between the two: after a while round from both.
    int last = 0;
    for (int tick = 0; tick < 100; ++tick)
        if (to_slit(sent_to(tick % 2 == 0 ? 40.5f : 38.5f))) last = tick;
    std::printf("last sent to the slit at turn %d\n", last);
    std::fflush(stdout);
    assert(last > 0 && last < 30);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_approach: %s\n", error.what());
    return 1;
}
