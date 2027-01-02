// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Act 3's undead dolls blow up as they die, for 400 to 650 in Hell. A hero who shoots steps away from those beside it
// when two of the blasts would take all its life; one who fights from close by, and one with life enough, fights on.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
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
    world.enter(make(d2d::d2s::kSorceress, "Caster"));
    auto& guard = world.join(make(d2d::d2s::kBarbarian, "Fighter"));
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
    const auto found = data->monsters.by_id.find("bonefetish1");
    assert(found != data->monsters.by_id.end());
    for (int index = 0; index < 2; ++index) {
        auto& doll = world.fight.monsters.emplace_back();
        doll.type = found->second;
        doll.id = 1000 + index;
        doll.difficulty = 2;
        doll.mode = "NU";
        doll.stats.level = 80;
        doll.stats.hit_points = doll.hit_points = 3000;
        doll.unit.y = 40.f + float(index) * 0.4f;
    }
    // Whether the hero steps off with the two dolls that far away and that much life left.
    const auto leaves = [&](World::Player& hero, float first, float second, int life) {
        world.act_as(hero);
        place(leader, 40.f, 40.f);
        place(guard, 40.f, 48.f);
        if (&hero == &guard) std::swap(leader.player.y, guard.player.y);
        world.fight.monsters[0].unit.x = 40.f + first;
        world.fight.monsters[1].unit.x = 40.f + second;
        auto& stats = hero.character.stats.values;
        stats[d2d::d2s::kLife] = stats[d2d::d2s::kMaxLife] = life << 8;
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        fighter.tick();
        static_cast<void>(fighter.fight(world, walker, commands, 10.f));
        const auto* move = commands.size() == 1 ? std::get_if<cmd::Move>(&commands.front()) : nullptr;
        return move && move->x < 39.f;
    };
    assert(leaves(leader, 1.f, 1.2f, 900));                     // both blasts
    assert(!leaves(leader, 1.f, 5.f, 900));                     // one it lives through
    assert(leaves(leader, 1.f, 5.f, 350));
    assert(!leaves(leader, 5.f, 6.f, 350));                     // out of reach
    assert(!leaves(leader, 1.f, 1.2f, 3000));
    assert(!leaves(guard, 1.f, 1.2f, 900));                     // it has to stand beside them
    for (auto& doll : world.fight.monsters) doll.type = data->monsters.by_id.at("fallen1");
    assert(!leaves(leader, 1.f, 1.2f, 900));                    // no blast to come
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_dolls: %s\n", error.what());
    return 1;
}
