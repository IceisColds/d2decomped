// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party with someone down (d2d's own: game.exe has no offline party): the leader fights on and
// drinks while a hero is raised, and spends the mana it keeps back; a follower is raised once the monsters
// near are dead, the leader at once.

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
    world.join(make(d2d::d2s::kBarbarian, "Fallen")).offline_follower = true;
    auto& lead = world.lead();
    auto& guard = *world.players[1];
    auto& fallen = *world.players[2];
    const Level* steppes = data->level(d2d::rules::level_ids::kOuterSteppes);
    assert(steppes);
    const auto [spot_x, spot_y] = steppes->nearest_free(float(steppes->ds1.width()) / 2, float(steppes->ds1.height()) / 2);
    world.act_as(lead);
    world.arrive(steppes, spot_x, spot_y, "the test");
    for (auto* hero : { &guard, &fallen }) {
        hero->player.x = lead.player.x;
        hero->player.y = lead.player.y;
    }
    world.fight.monsters.clear();
    auto beast = make_monster(*data, 0, lead.player.x + 1.5f, lead.player.y, rng, 0, true, 1, steppes->id);   // a Skeleton
    beast.aware = true;
    world.fight.add_monster(std::move(beast), world.level);
    world.act_as(fallen);
    world.become_ghost(fallen);
    world.act_as(lead);
    assert(fallen.body);

    // The skill the leader uses in twenty turns, 0 for none.
    const auto uses = [&](auto&& turn) {
        for (int tick = 0; tick < 20; ++tick)
            for (const auto& command : turn())
                if (const auto* use = std::get_if<cmd::UseSkill>(&command)) return use->skill;
        return 0;
    };
    // While the Barbarian's raised she casts, and drinks at a third of her life.
    fallen.body->raisers = 1;
    d2d::autopilot::Brain brain;
    brain.set_enabled(true);
    assert(d2d::autopilot::waiting_for_rescue(world));
    assert(uses([&] { return brain.tick_party(world).commands; }) == ball);
    lead.character.stats.values[d2d::d2s::kLife] = lead.character.stats.get(d2d::d2s::kMaxLife) * 45 / 100;
    d2d::autopilot::Brain thirsty;
    thirsty.set_enabled(true);
    bool drank = false;
    for (int tick = 0; tick < 200 && !drank; ++tick)
        drank = std::ranges::any_of(thirsty.tick_party(world).commands, [](const Command& command) {
            return std::holds_alternative<cmd::UseBelt>(command) || std::holds_alternative<cmd::UseItem>(command); });
    assert(drank);
    lead.character.stats.values[d2d::d2s::kLife] = lead.character.stats.get(d2d::d2s::kMaxLife);
    std::puts("OK: the leader fights on through a rescue");

    // Under three tenths of her mana, with the Paladin on the beast: kept back, unless someone's down.
    lead.character.stats.values[d2d::d2s::kMana] = 50 << 8;
    guard.player.x = world.fight.monsters.back().unit.x;
    guard.player.y = world.fight.monsters.back().unit.y;
    const auto casts = [&] {
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        return uses([&] {
            std::vector<Command> commands;
            fighter.tick();
            fighter.fight(world, walker, commands, 7.f);
            return commands;
        });
    };
    const int down = casts();
    const auto body = std::exchange(fallen.body, std::nullopt);
    const int unhurt = casts();
    fallen.body = body;
    std::printf("someone down %d, no one %d (ball %d)\n", down, unhurt, ball);
    assert(down == ball && unhurt != ball);
    std::puts("OK: her mana goes on a fight with someone down");

    // The follower raises when the beast is dead, not before; its leader at once.
    const auto raises = [&](const World::Player& whom) {
        d2d::autopilot::Brain helper;
        bool raised = false;
        for (int tick = 0; tick < 6; ++tick) {
            std::vector<Order> orders;
            helper.assist(world, guard, orders);
            raised = raised || std::ranges::any_of(orders, [&](const Order& order) {
                const auto* use = std::get_if<cmd::UseSkill>(&order.command);
                return use && use->skill == kResurrectSkill && use->unit == whom.id; });
        }
        return raised;
    };
    fallen.body->raisers = 0;
    guard.player.x = lead.player.x;
    guard.player.y = lead.player.y;
    assert(!raises(fallen));
    auto& monster = world.fight.monsters.back();
    const auto life = std::exchange(monster.hit_points, 0);
    assert(raises(fallen));
    monster.hit_points = life;
    fallen.body.reset();
    fallen.ghost = false;
    world.become_ghost(lead);
    assert(lead.body && raises(lead));
    std::puts("OK: a follower is raised after the fight, the leader in it");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_rescue: %s\n", error.what());
    return 1;
}
