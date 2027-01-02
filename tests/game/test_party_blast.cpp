// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A Fire Enchanted boss blows up as it dies: the council's took a party of four from full life, once a playthrough.
// Near its death those who fight from close by step away and leave it to one who shoots, if there is one, and only when
// the blast would kill.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
#include <fighter.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <uniques.hpp>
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
    world.enter(make(d2d::d2s::kSorceress, "Leader"));
    auto& guard = world.join(make(d2d::d2s::kBarbarian, "Guard"));
    guard.offline_follower = true;
    auto& leader = world.lead();
    leader.autopiloted = true;
    const auto& spells = data->skills.class_ids[d2d::d2s::kSorceress];
    auto& firebolt = leader.character.stats.skills[std::size_t(std::ranges::find(spells, data->skills.by_name.at("Fire Bolt")) - spells.begin())];
    firebolt = 1;

    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    const std::uint32_t now = 3000 * kTickMs;
    world.tick({}, now, now - kTickMs);
    world.fight.monsters.clear();
    auto& boss = world.fight.monsters.emplace_back();
    const auto fallen = data->monsters.by_id.find("fallen1");
    assert(fallen != data->monsters.by_id.end());
    boss.type = fallen->second;
    boss.id = 1000;
    boss.boss = d2d::rules::Boss::superunique;
    boss.difficulty = 1;
    boss.mode = "NU";
    boss.unit.y = 40.f;
    // What the guard does with the boss that far off, `percent` of its life left.
    const auto decide = [&](int most, int percent, float offset, bool fire) {
        world.act_as(guard);
        place(leader, 40.f, 44.f);
        place(guard, 40.f, 40.f);
        boss.unit.x = 40.f + offset;
        boss.stats.hit_points = most;
        boss.hit_points = most * percent / 100;
        boss.mods.assign(1, fire ? d2d::rules::umod::fire : d2d::rules::umod::cold);
        auto& stats = guard.character.stats.values;
        stats[d2d::d2s::kLife] = stats[d2d::d2s::kMaxLife] = 700 << 8;
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        fighter.tick();
        static_cast<void>(fighter.fight(world, walker, commands, 10.f));
        return commands;
    };
    const auto strikes = [](const std::vector<Command>& commands) {
        return commands.size() == 1 && std::holds_alternative<cmd::UseSkill>(commands.front());
    };
    const auto leaves = [](const std::vector<Command>& commands) {
        const auto* move = commands.size() == 1 ? std::get_if<cmd::Move>(&commands.front()) : nullptr;
        return move && move->x < 39.f;
    };
    constexpr int kCouncil = 30000;
    assert(strikes(decide(kCouncil, 50, 1.f, true)));
    assert(leaves(decide(kCouncil, 5, 1.f, true)));
    assert(decide(kCouncil, 5, 3.f, true).empty());             // clear of it, and it doesn't go back
    assert(strikes(decide(kCouncil, 5, 1.f, false)));           // no blast to come
    assert(strikes(decide(2000, 5, 1.f, true)));                // one it lives through
    leader.autopiloted = false;                                 // a person's, who may stand idle
    assert(strikes(decide(kCouncil, 5, 1.f, true)));
    leader.autopiloted = true;
    firebolt = 0;                                               // nothing to hurt it with
    assert(strikes(decide(kCouncil, 5, 1.f, true)));
    firebolt = 1;
    assert(leaves(decide(kCouncil, 5, 1.f, true)));
    leader.ghost = true;                                        // no one left who shoots
    assert(strikes(decide(kCouncil, 5, 1.f, true)));
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_blast: %s\n", error.what());
    return 1;
}
