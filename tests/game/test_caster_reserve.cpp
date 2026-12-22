// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A caster leading an offline party keeps a third of its mana or so for when
// it's needed (Fighter::attack_for, d2d's own: game.exe has no offline party).
// With a follower on the monster, a Sorceress short of mana neither casts Fire
// Bolt nor walks up to swing at it four cells off: she stands. One beside her she
// strikes with her weapon. Alone, with the follower away from it, or with mana to
// spare, she casts, and Frozen Armor too (Fighter::buff). With followers she
// comes within six cells first, where they fight along; alone she casts from 7.5. In Act 5 a leader casting every
// spell it could drank twenty mana potions a minute and went home for more.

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
    world.enter(make(1, "Caster"));
    world.join(make(3, "Guard")).offline_follower = true;
    auto& leader = world.lead();
    auto& guard = *world.players.back();
    world.act_as(leader);

    const auto bolt = data->skills.by_name.find("Fire Bolt");
    assert(bolt != data->skills.by_name.end());
    const auto& sorceress = data->skills.class_ids[1];
    const auto slot = std::ranges::find(sorceress, bolt->second);
    assert(slot != sorceress.end());
    leader.character.stats.skills[std::size_t(slot - sorceress.begin())] = 1;
    leader.character.stats.values[d2d::d2s::kMaxMana] = 231 << 8;
    leader.character.stats.values[d2d::d2s::kMana] = 40 << 8;   // under a third

    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    std::uint32_t now = 3000 * kTickMs;
    world.tick({}, now, now - kTickMs);
    world.act_as(leader);
    place(leader, 40.f, 40.f);
    using MonType = decltype(data->monsters.types)::value_type;
    const auto kind = std::ranges::find_if(data->monsters.types, [](const MonType& row) { return row.is_att && row.size == 1; });
    assert(kind != data->monsters.types.end());
    world.fight.monsters.clear();
    auto& foe = world.fight.monsters.emplace_back();
    foe.type = int(kind - data->monsters.types.begin());
    foe.id = 0x7ffff0;
    foe.hit_points = foe.stats.hit_points = 100000;
    foe.mode = "NU";
    foe.stun_until = ~0u;                                       // it stands and doesn't strike back
    foe.unit.x = 44.f;
    foe.unit.y = 40.f;

    // The skill the leader's first attack goes out with, -1 none; whether she moved.
    const auto first_cast = [&](float guard_x, float foe_x, bool& moved) {
        place(guard, guard_x, 40.f);
        place(leader, 40.f, 40.f);
        world.fight.monsters[0].unit.x = foe_x;
        moved = false;
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        for (int tick = 0; tick < 10; ++tick) {
            fighter.tick();
            static_cast<void>(fighter.fight(world, walker, commands, 10.f));
            for (const auto& command : commands) {
                if (const auto* use = std::get_if<cmd::UseSkill>(&command)) return use->skill;
                if (std::holds_alternative<cmd::Move>(command)) moved = true;
            }
            commands.clear();
        }
        return -1;
    };
    bool moved = false;
    const int alone = first_cast(80.f, 44.f, moved);
    assert(alone == bolt->second);
    const int away = first_cast(36.f, 44.f, moved);
    assert(away == bolt->second);
    const int held = first_cast(43.f, 44.f, moved);
    std::printf("alone: skill %d; a follower beside, the monster 4 cells off: skill %d, moved %d (Fire Bolt %d)\n", alone, held, int(moved), bolt->second);
    assert(held < 0 && !moved);
    const int close = first_cast(42.f, 41.f, moved);
    std::printf("the monster beside her: skill %d\n", close);
    assert(close == 0);
    leader.character.stats.values[d2d::d2s::kMana] = 200 << 8;
    const int spare = first_cast(43.f, 44.f, moved);
    std::printf("mana to spare, a follower beside the monster: skill %d\n", spare);
    assert(spare == bolt->second);

    const int distant = first_cast(36.f, 47.5f, moved);
    assert(distant < 0 && moved);
    guard.offline_follower = false;
    const int distant_alone = first_cast(36.f, 47.5f, moved);
    guard.offline_follower = true;
    assert(distant_alone == bolt->second);

    const auto armor = data->skills.by_name.find("Frozen Armor");
    assert(armor != data->skills.by_name.end());
    const auto armor_slot = std::ranges::find(sorceress, armor->second);
    assert(armor_slot != sorceress.end());
    leader.character.stats.skills[std::size_t(armor_slot - sorceress.begin())] = 1;
    const auto buffs = [&] {
        d2d::autopilot::Fighter fighter;
        std::vector<Command> commands;
        return fighter.buff(world, commands, true);
    };
    assert(buffs());
    leader.character.stats.values[d2d::d2s::kMana] = 8 << 8;    // over a third of it: the attacks come first
    assert(!buffs());
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_caster_reserve: %s\n", error.what());
    return 1;
}
