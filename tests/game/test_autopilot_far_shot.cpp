// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The Grand Vizier over the rock (d2d's own: game.exe has no autopilot): Storm Casters fly, and one fled where no path
// leads. A hero after him who can come no nearer but has a clear shot throws from there, past his usual range, and
// with rock between them goes round to where he has one.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <fighter.hpp>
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
    world.enter(make(d2d::d2s::kNecromancer, "Leader"));
    auto& leader = world.lead();

    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    const std::uint32_t now = 3000 * kTickMs;
    world.tick({}, now, now - kTickMs);
    world.fight.monsters.clear();
    // Rock from the hero's side to the foe, open to what flies.
    const int width = open.ds1.width() * 5;
    for (std::size_t spot = 0; spot < open.walk.size(); ++spot)
        if (int(spot % std::size_t(width)) >= 41 * 5) open.walk[spot] = 1;
    const auto fallen = data->monsters.by_id.find("fallen1");
    assert(fallen != data->monsters.by_id.end());
    auto& foe = world.fight.monsters.emplace_back();
    foe.type = fallen->second;
    foe.id = 1000;
    foe.hit_points = foe.stats.hit_points = 10000;
    foe.mode = "NU";
    foe.unit.y = 40.f;
    world.act_as(leader);
    place(leader, 40.7f, 40.f);
    auto& stats = leader.character.stats;
    stats.values[d2d::d2s::kMaxMana] = stats.values[d2d::d2s::kMana] = 200 << 8;
    const auto& ids = data->skills.class_ids[d2d::d2s::kNecromancer];
    stats.skills[std::size_t(std::ranges::find(ids, data->skills.by_name.at("Bone Spear")) - ids.begin())] = 20;
    const auto throws = [&](float off, int wanted) {
        foe.unit.x = 40.7f + off;
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        for (int tick = 0; tick < 50; ++tick) {
            std::vector<Command> commands;
            fighter.tick();
            fighter.fight(world, walker, commands, 7.5f, wanted);
            if (std::ranges::any_of(commands, [](const Command& order) { return std::holds_alternative<cmd::UseSkill>(order); })) return true;
        }
        return false;
    };
    assert(throws(7.f, 0));
    assert(throws(9.f, 0));
    std::puts("OK: he throws at the one he's after from as near as he gets");
    assert(!throws(9.f, -1));
    assert(!throws(20.f, 0));
    std::puts("OK: not at any other, nor from too far");

    // A pillar no shot passes, before the spot nearest the foe.
    for (int sub_y = 38 * 5; sub_y < 42 * 5; ++sub_y)
        for (int sub_x = 42 * 5; sub_x < 43 * 5; ++sub_x) open.walk[std::size_t(sub_y) * std::size_t(width) + std::size_t(sub_x)] = 5;
    foe.unit.x = 48.f;
    const auto goes_round = [&](int wanted) {
        place(leader, 40.7f, 40.f);
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        for (int tick = 0; tick < 300; ++tick) {
            std::vector<Command> commands;
            fighter.tick();
            fighter.fight(world, walker, commands, 7.5f, wanted);
            for (const auto& order : commands) {
                if (std::holds_alternative<cmd::UseSkill>(order))
                    return d2d::autopilot::clear_line(open, float(leader.player.x), float(leader.player.y), 48.f, 40.f, d2d::autopilot::kMissileMask);
                if (const auto* step = std::get_if<cmd::Move>(&order)) place(leader, step->x, step->y);
            }
        }
        return false;
    };
    assert(goes_round(0));
    assert(!goes_round(-1));
    std::puts("OK: round to where the rock isn't between them");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_far_shot: %s\n", error.what());
    return 1;
}
