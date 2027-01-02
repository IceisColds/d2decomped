// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Astra's audit of 2026-12-31: a pack left alone still counts as danger, a walk that was over at once starts again when
// the hero is pushed off, a target kept through a turn stays inside the guard, two dolls' blasts are the
// two worst, the step from one right on top of him leads away, and Static Field out of reach leaves her other spells.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
#include <fighter.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <walker.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kSorceress, "Lyra", false, true, rng);
    Character character;
    character.name = "Lyra";
    character.character_class = d2d::d2s::kSorceress;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    character.expansion = true;
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    auto& lyra = world.lead();
    auto& open = const_cast<Level&>(*data->level(d2d::rules::level_ids::kBloodMoor));
    world.level = &open;
    world.fight.enter(&open);
    lyra.player.x = lyra.target_x = lyra.player.goal_x = 40.f;
    lyra.player.y = lyra.target_y = lyra.player.goal_y = 41.f;

    using d2d::autopilot::Walker;
    std::ranges::fill(open.walk, std::uint16_t(0));
    Walker cached, fresh_walk;
    std::vector<Command> commands;
    const auto first = cached.to(world, commands, 40.f, 41.f, 0.3f);
    commands.clear();
    const auto moved = cached.to(world, commands, 40.9f, 41.f, 0.3f);
    const auto cached_count = commands.size();
    commands.clear();
    const auto control = fresh_walk.to(world, commands, 40.9f, 41.f, 0.3f);
    std::printf("moving goal: initial_arrival=%d reused_arrival=%d orders=%zu fresh_walking=%d orders=%zu\n",
        first == Walker::State::arrived, moved == Walker::State::arrived, cached_count, control == Walker::State::walking, commands.size());
    assert(moved == Walker::State::arrived && cached_count == 0);              // within a cell it's let be
    commands.clear();
    Walker displaced;
    static_cast<void>(displaced.to(world, commands, 40.f, 41.f, 0.3f));
    lyra.player.x = 36.f;
    const auto pushed = displaced.to(world, commands, 40.f, 41.f, 0.3f);
    std::printf("displaced four cells: arrival=%d reached=%d orders=%zu\n", pushed == Walker::State::arrived, displaced.reached(), commands.size());
    assert(pushed == Walker::State::walking && !commands.empty());
    lyra.player.x = 40.f;
    world.fight.monsters.clear();
    for (int member = 0; member < 6; ++member) {
        auto& foe = world.fight.monsters.emplace_back(make_monster(*data, data->monsters.by_id.at("fallen1"), 46.f + float(member % 3) * 0.6f, 41.f + float(member / 3) * 0.6f, rng, 0));
        foe.id = 2000 + member;
    }
    d2d::autopilot::Fighter fighter;
    Walker walker;
    for (int sight = 0; sight < 6; ++sight) {
        for (const float spot : { 40.f, 20.f }) {
            lyra.player.x = lyra.target_x = lyra.player.goal_x = spot;
            commands.clear();
            fighter.tick();
            static_cast<void>(fighter.fight(world, walker, commands, 7.5f));
        }
    }
    lyra.player.x = lyra.target_x = lyra.player.goal_x = 45.f;
    d2d::autopilot::Fighter clean;
    std::printf("pack: fresh=%d ignored=%d sight=%d\n", clean.hostiles(world, 3.f), fighter.hostiles(world, 3.f), fighter.in_sight(world, 3.f));
    assert(clean.threats(world, 3.f) == 6 && fighter.hostiles(world, 3.f) == 0 && fighter.threats(world, 3.f) == 6);
    // Over the level's edge they're still left alone; somewhere else is a new start.
    auto elsewhere = fighter;
    fighter.crossed();
    elsewhere.forget();
    assert(fighter.hostiles(world, 3.f) == 0 && elsewhere.hostiles(world, 3.f) == 6);
    // Behind a wall no one shoots over, those left alone are no danger.
    const std::size_t wide = std::size_t(open.ds1.width()) * 5;
    for (std::size_t row = 0; row < std::size_t(open.ds1.height()) * 5; ++row) open.walk[row * wide + 227] = 4;
    assert(fighter.threats(world, 3.f) == 0);
    std::ranges::fill(open.walk, std::uint16_t(0));
    lyra.pmode = 1;
    d2d::autopilot::Fighter locked;
    for (int tick = 0; tick < 21; ++tick) {
        locked.guard(tick % 2 ? 47.2f : 46.f, 41.f, 0.2f);
        commands.clear();
        locked.tick();
        static_cast<void>(locked.fight(world, walker, commands, 10.f));
    }
    locked.guard(32.f, 32.f, 1.f);
    clean.guard(32.f, 32.f, 1.f);
    locked.tick();
    commands.clear();
    const bool kept = locked.fight(world, walker, commands, 10.f);
    const bool normal = clean.fight(world, walker, commands, 10.f);
    std::printf("outside guard: fresh=%d committed=%d still_engaged=%d\n", normal, kept, locked.engaged_near(world, 46.f, 41.f, 2.f));
    assert(!normal && !kept);
    lyra.pmode = -1;
    auto& stats = lyra.character.stats.values;
    world.fight.monsters.clear();
    const auto found = data->monsters.by_id.find("bonefetish1");
    if (found == data->monsters.by_id.end()) return 1;
    for (int index = 0; index < 3; ++index) {
        auto& doll = world.fight.monsters.emplace_back();
        doll.type = found->second;
        doll.id = 1000 + index;
        doll.difficulty = 2;
        doll.mode = "NU";
        doll.stats.level = index == 2 ? 80 : 1;
        doll.stats.hit_points = doll.hit_points = 3000;
        doll.unit.y = 41.f;
        doll.unit.x = 45.4f + float(index) * 0.2f;
    }
    const auto retreats = [&](int health) {
        stats[d2d::d2s::kLife] = stats[d2d::d2s::kMaxLife] = health << 8;
        d2d::autopilot::Fighter evader;
        commands.clear();
        evader.tick();
        static_cast<void>(evader.fight(world, walker, commands, 10.f));
        const auto* move = commands.size() == 1 ? std::get_if<cmd::Move>(&commands.front()) : nullptr;
        return move ? float(move->x) : -1.f;
    };
    const auto weak_first = retreats(350);
    std::swap(world.fight.monsters[0], world.fight.monsters[2]);
    const auto strong_first = retreats(350);
    world.fight.monsters.front().unit.x = 45.f;
    const auto overlap = retreats(1);
    std::printf("dolls: weak_first_move_x=%.1f strong_first_move_x=%.1f overlapping_move_x=%.1f player_x=45\n", double(weak_first), double(strong_first), double(overlap));
    assert(weak_first >= 0.f && weak_first == strong_first && std::abs(overlap - 45.f) > 1.f);
    const auto field = data->skills.by_name.at("Static Field");
    const auto& ids = data->skills.class_ids[std::size_t(d2d::d2s::kSorceress)];
    const auto slot = std::size_t(std::ranges::find(ids, field) - ids.begin());
    if (slot >= ids.size()) return 1;
    lyra.character.stats.skills[slot] = 6;
    stats[d2d::d2s::kLife] = stats[d2d::d2s::kMaxLife] = 100 << 8;
    stats[d2d::d2s::kMana] = stats[d2d::d2s::kMaxMana] = 200 << 8;
    world.fight.monsters.clear();
    auto& boss = world.fight.monsters.emplace_back();
    boss.type = data->monsters.by_id.at("fallen1");
    boss.id = 1000;
    boss.boss = d2d::rules::Boss::superunique;
    boss.stats.hit_points = boss.hit_points = 10000;
    boss.mode = "NU";
    boss.unit.x = 49.f;
    boss.unit.y = 41.f;
    const auto field_test = [&](int rank) {
        lyra.character.stats.skills[slot] = std::uint8_t(rank);
        d2d::autopilot::Fighter caster;
        Walker approach;
        int empty = 0, moves = 0, spells = 0;
        for (int tick = 0; tick < 12; ++tick) {
            commands.clear();
            caster.tick();
            if (caster.fight(world, approach, commands, 12.f) && commands.empty()) ++empty;
            for (const auto& order : commands) {
                moves += std::holds_alternative<cmd::Move>(order);
                spells += std::holds_alternative<cmd::UseSkill>(order);
            }
        }
        std::printf("field rank=%d empty_engaged=%d moves=%d skills=%d\n", rank, empty, moves, spells);
        return std::pair{ moves, spells };
    };
    assert(field_test(6).first > 0);                              // on open ground she steps up for it
    for (std::size_t row = 0; row < std::size_t(open.ds1.height()) * 5; ++row) open.walk[row * wide + 227] = 1;
    assert(field_test(6).second > 0);                             // across what she can't walk, her others
    assert(field_test(0).second > 0);
    // Another hero leads: the last one's build isn't theirs, the settings stay.
    d2d::autopilot::Brain brain;
    const auto build = brain.status().build;
    brain.set_build(build == d2d::autopilot::Build(1) ? d2d::autopilot::Build(2) : d2d::autopilot::Build(1));
    brain.cycle_farm_target();
    const std::string target(brain.status().farm_target);
    brain.new_hero();
    assert(brain.status().build == build && std::string(brain.status().farm_target) == target);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_audit: %s\n", error.what());
    return 1;
}
