// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A Druid plays for the party (d2d's own: the autopilot's): Fissure till 30, then the wind with a bear in front. He
// casts his armour, his spirit, his bear and Hurricane again when they're gone, not by the clock; in his Hurricane he
// goes in close and stays, while he has the life for it and it hurts what he fights; and no two casts running aim alike.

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
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;
using d2d::autopilot::Snapshot;

namespace {

// The spell `commands` cast, null none.
const cmd::UseSkill* spell(const std::vector<Command>& commands) {
    for (const auto& command : commands)
        if (const auto* use = std::get_if<cmd::UseSkill>(&command)) return use;
    return nullptr;
}

int cast_of(const std::vector<Command>& commands) {
    const auto* use = spell(commands);
    return use ? use->skill : -1;
}

void place(World::Player& player, float spot_x, float spot_y) {
    player.player.x = player.target_x = player.player.goal_x = spot_x;
    player.player.y = player.target_y = player.player.goal_y = spot_y;
    player.player.walking = false;
    player.player.path.clear();
}

int points(const Snapshot& snap, const char* name) { return int(snap.skills[std::size_t(d2d::autopilot::class_skill_index(snap, name))]); }

void spend(Snapshot& snap, bool endgame) {
    for (int next = d2d::autopilot::next_skill_index(snap, endgame); next >= 0; next = d2d::autopilot::next_skill_index(snap, endgame)) {
        ++snap.skills[std::size_t(next)];
        --snap.skill_points;
    }
}

}  // namespace

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);

    // The plans, a point a level: Fissure as soon as he may, no wind before 30, and there one reset for it.
    Snapshot grown;
    grown.game_data = &*data;
    grown.character_class = d2d::d2s::kDruid;
    int resets = 0;
    for (int level = 2; level <= 80; ++level) {
        grown.level = level;
        ++grown.skill_points;
        spend(grown, level >= d2d::autopilot::endgame_level(grown.character_class));
        if (level == 14) assert(points(grown, "Eruption") >= 1 && points(grown, "Oak Sage") == 1 && points(grown, "Cyclone Armor") == 1);
        if (level == 26) assert(points(grown, "Eruption") >= 12 && points(grown, "Tornado") == 0);
        if (!d2d::autopilot::gains_by_reset(grown)) continue;
        std::printf("a reset at level %d\n", level);
        assert(level == 30);
        ++resets;
        for (auto& count : grown.skills) grown.skill_points += std::exchange(count, std::uint8_t(0));
        spend(grown, true);
        assert(points(grown, "Tornado") >= 5 && points(grown, "Hurricane") >= 1 && points(grown, "Summon Grizzly") == 1);
    }
    assert(resets == 1);
    assert(points(grown, "Tornado") == 20 && points(grown, "Hurricane") == 20 && points(grown, "Oak Sage") == 10 && points(grown, "Cyclone Armor") == 10);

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
    const auto skill = [&](std::string_view name) { return data->skills.by_name.at(std::string(name)); };
    const auto& ids = data->skills.class_ids[std::size_t(d2d::d2s::kDruid)];
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kSorceress, "Leader"));
    world.join(make(d2d::d2s::kDruid, "Rowan")).offline_follower = true;
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    open.warps.clear();
    world.level = &open;
    world.fight.enter(&open);
    const std::uint32_t now = 3000 * kTickMs;
    world.act_as(world.lead());
    world.tick({}, now, now - kTickMs);
    auto& hero = *world.players.back();
    auto& stats = hero.character.stats;
    const auto learn = [&](std::string_view name, int count) { stats.skills[std::size_t(std::ranges::find(ids, skill(name)) - ids.begin())] = std::uint8_t(count); };
    stats.values[d2d::d2s::kMana] = stats.values[d2d::d2s::kMaxMana] = 300 << 8;
    stats.values[d2d::d2s::kLife] = stats.values[d2d::d2s::kMaxLife] = 300 << 8;
    place(hero, 40.f, 40.f);
    place(world.lead(), 42.f, 42.f);
    world.act_as(hero);
    const auto stand = [&](float away, std::string_view type = "fallen1") {
        world.fight.monsters.clear();
        auto& foe = world.fight.monsters.emplace_back();
        foe.type = data->monsters.by_id.at(std::string(type));
        foe.id = 1000;
        foe.hit_points = foe.stats.hit_points = 10000;
        foe.mode = "NU";
        foe.unit.x = 40.f + away;
        foe.unit.y = 40.f;
    };
    d2d::autopilot::Walker walker;
    const auto fights = [&](d2d::autopilot::Fighter& fighter) {
        std::vector<Command> commands;
        fighter.tick();
        const bool engaged = fighter.fight(world, walker, commands, 10.f);
        assert(engaged);
        return commands;
    };
    const auto first = [&] { d2d::autopilot::Fighter fighter; return cast_of(fights(fighter)); };
    const auto buffs = [&](d2d::autopilot::Fighter& fighter, int ticks = 1) {
        for (int tick = 0; tick < ticks; ++tick) fighter.tick();
        std::vector<Command> commands;
        const bool cast = fighter.buff(world, commands, false);
        assert(cast == (cast_of(commands) >= 0));
        return cast_of(commands);
    };
    constexpr int kMinutes = 5 * 60 * 25;

    // Fissure, then the wind while its delay runs; the wind from close by only.
    const int fissure = skill("Eruption"), tornado = skill("Tornado"), hurricane = skill("Hurricane");
    learn("Eruption", 5);
    learn("Tornado", 5);
    stand(2.5f);
    assert(first() == fissure);
    learn("Eruption", 0);
    assert(first() == tornado);
    stand(4.5f);
    assert(first() == -1);

    // Five casts from one spot at one monster aim at five spots, none a cell off it.
    stand(2.5f);
    std::set<float> aims;
    d2d::autopilot::Fighter thrower;
    for (int shot = 0; shot < 5; ++shot) {
        const auto commands = fights(thrower);
        const auto* thrown = spell(commands);
        assert(thrown && thrown->skill == tornado && thrown->x > 41.5f && thrown->x < 43.5f);
        aims.insert(thrown->x);
    }
    assert(aims.size() == 5);

    // His lasting spells: each once, and again once it's gone, however long that takes.
    world.fight.monsters.clear();
    d2d::autopilot::Fighter keeper;
    learn("Oak Sage", 1);
    assert(buffs(keeper) == skill("Oak Sage"));
    auto& spirit = hero.pets.emplace_back();
    spirit.skill = skill("Oak Sage");
    spirit.monster.hit_points = 100;
    spirit.monster.mode = "NU";
    assert(buffs(keeper, kMinutes) == -1);
    learn("Summon Grizzly", 1);
    assert(buffs(keeper) == skill("Summon Grizzly"));
    learn("Summon Grizzly", 0);
    hero.pets.clear();
    assert(buffs(keeper, 200) == skill("Oak Sage"));
    learn("Oak Sage", 0);
    learn("Cyclone Armor", 1);
    assert(buffs(keeper) == skill("Cyclone Armor"));
    hero.absorb_skill = skill("Cyclone Armor");
    hero.absorb_pool = 10 << 8;
    assert(buffs(keeper, kMinutes) == -1);
    hero.absorb_pool = 0;
    assert(buffs(keeper) == skill("Cyclone Armor"));
    learn("Cyclone Armor", 0);

    // Hurricane with a monster near, not on an empty field, and not on top of itself.
    learn("Hurricane", 1);
    d2d::autopilot::Fighter stormer;
    assert(buffs(stormer) == -1);
    stand(4.f);
    assert(buffs(stormer) == hurricane);
    hero.self_states.push_back({ hurricane, 1, world.now + 10000 });
    assert(buffs(stormer, 1000) == -1);

    // In it he goes in from where he'd cast without it, and doesn't step back after a few casts.
    const auto stays = [&] {
        d2d::autopilot::Fighter fighter;
        for (int shot = 0; shot < 6; ++shot)
            if (cast_of(fights(fighter)) != tornado) return false;
        return true;
    };
    stand(2.5f);
    assert(first() == -1);
    stand(1.4f);
    assert(stays());
    stats.values[d2d::d2s::kLife] = 140 << 8;                   // under half his life
    assert(!stays());
    stand(2.5f);
    assert(first() == tornado);
    stats.values[d2d::d2s::kLife] = 300 << 8;
    hero.self_states.clear();
    stand(1.4f);
    assert(!stays());

    std::puts("OK: a Druid plays Fissure, then the wind behind a bear");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_druid: %s\n", error.what());
    return 1;
}
