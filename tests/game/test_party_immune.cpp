// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party's caster leader and a monster none of its spells can hurt (d2d's own: game.exe has no offline
// party): it's left to the follower on it, from a distance. A Sorceress went at Witch Doctor Endugu with her staff.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <ds1.hpp>
#include <fighter.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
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
        character.stats.values[d2d::d2s::kMaxLife] = character.stats.values[d2d::d2s::kLife] = 250 << 8;
        character.stats.values[d2d::d2s::kMaxMana] = character.stats.values[d2d::d2s::kMana] = 200 << 8;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    auto sorceress = make(d2d::d2s::kSorceress, "Leader");
    const auto& ids = data->skills.class_ids[d2d::d2s::kSorceress];
    const int ball = data->skills.by_name.at("Fire Ball");
    sorceress.stats.skills[std::size_t(std::ranges::find(ids, ball) - ids.begin())] = 12;
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(sorceress));
    world.join(make(d2d::d2s::kPaladin, "Guard")).offline_follower = true;
    auto& lead = world.lead();
    auto& guard = *world.players[1];
    const Level* steppes = data->level(d2d::rules::level_ids::kOuterSteppes);
    assert(steppes);
    const auto [spot_x, spot_y] = steppes->nearest_free(float(steppes->ds1.width()) / 2, float(steppes->ds1.height()) / 2);
    world.act_as(lead);
    world.arrive(steppes, spot_x, spot_y, "the test");
    world.fight.monsters.clear();
    const auto put = [&](float off, int fire) {          // a skeleton that far from her, with so much more fire resistance
        auto beast = make_monster(*data, 0, lead.player.x + off, lead.player.y, rng, 0, true, 1, steppes->id);
        beast.aware = true;
        beast.boss_res[2] = fire;
        world.fight.add_monster(std::move(beast), world.level);
    };
    const auto stand_guard = [&](float off) {
        guard.player.x = lead.player.x + off;
        guard.player.y = lead.player.y;
    };
    const auto first = [&] {
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        for (int tick = 0; tick < 20 && commands.empty(); ++tick) {
            fighter.tick();
            fighter.fight(world, walker, commands, 7.f);
        }
        return commands;
    };
    const auto casts_at = [&](const std::vector<Command>& commands, std::size_t index) {
        const auto* use = commands.empty() ? nullptr : std::get_if<cmd::UseSkill>(&commands.front());
        return use && use->skill == ball && use->unit == world.fight.monsters[index].id;
    };
    put(3.f, 100);
    stand_guard(3.f);
    assert(first().empty());
    std::puts("OK: she leaves one her fire can't hurt to the Paladin on it");
    stand_guard(-6.f);
    const auto alone = first();
    assert(!alone.empty() && std::holds_alternative<cmd::UseSkill>(alone.front()));
    std::puts("OK: with no one on it she uses her staff");
    put(5.f, 0);
    stand_guard(3.f);
    assert(casts_at(first(), 1));
    std::puts("OK: what her fire hurts comes first, though it's further");
    world.fight.monsters.clear();
    put(0.8f, 100);
    stand_guard(0.8f);
    const auto close = first();
    assert(!close.empty() && std::holds_alternative<cmd::Move>(close.front()));
    std::puts("OK: beside her, she steps away from it");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_immune: %s\n", error.what());
    return 1;
}
